#include "book_types.hpp"
#include "engine.hpp"
#include "order.hpp"
#include "orderbook.hpp"
#include "ordertype.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <map>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>


// =============================================================================
// 1. Plain tests: TEST(SuiteName, TestName)
//    For tests that build everything it needs itself.
// =============================================================================

// orders
TEST(OrderTest, ConstructorStoresFields) {
    // Arrange + Act
    Order order(42, Side::Buy, OrderType::Limit, 100, 10);

    // Assert
    //   EXPECT_* records a failure and keeps going.
    //   ASSERT_* records a failure and stops this test immediately. Use it when
    //   the lines after it would crash otherwise (e.g. dereferencing).
    EXPECT_EQ(order.getOrderId(), 42u);   // 'u' suffix: avoids signed/unsigned warnings
    EXPECT_EQ(order.getSide(), Side::Buy);
    EXPECT_EQ(order.getRemainingQuantity(), 10u);
    ASSERT_TRUE(order.hasPrice());
    EXPECT_EQ(order.getPrice(), 100u);
}

TEST(OrderTest, ConstructFromNewOrderRequest) {
    Order order(NewOrder(7, Side::Sell, OrderType::Limit, 101, 25));

    EXPECT_EQ(order.getOrderId(), 7u);
    EXPECT_EQ(order.getSide(), Side::Sell);
    EXPECT_EQ(order.getOrderType(), OrderType::Limit);
    EXPECT_EQ(order.getPrice(), 101u);
    EXPECT_EQ(order.getRemainingQuantity(), 25u);
}

// --- Request validation: done when the request is constructed ---

TEST(NewOrderTest, ZeroQuantityThrows) {
    EXPECT_THROW(NewOrder(1, Side::Buy, OrderType::Limit, 100, 0), std::invalid_argument);
}

TEST(NewOrderTest, LimitOrderWithoutPriceThrows) {
    EXPECT_THROW(NewOrder(1, Side::Buy, OrderType::Limit, std::nullopt, 10), std::invalid_argument);
}

TEST(NewOrderTest, LimitOrderWithZeroPriceThrows) {
    EXPECT_THROW(NewOrder(1, Side::Buy, OrderType::Limit, 0, 10), std::invalid_argument);
}

TEST(NewOrderTest, MarketOrderWithoutPriceIsFine) {
    EXPECT_NO_THROW(NewOrder(1, Side::Buy, OrderType::Market, std::nullopt, 10));
}

TEST(ModifyOrderTest, NothingToModifyThrows) {
    EXPECT_THROW(ModifyOrder(1, std::nullopt, std::nullopt), std::invalid_argument);
}

TEST(ModifyOrderTest, ZeroPriceOrQuantityThrows) {
    EXPECT_THROW(ModifyOrder(1, 0, std::nullopt), std::invalid_argument);
    EXPECT_THROW(ModifyOrder(1, std::nullopt, 0), std::invalid_argument);
}

TEST(ModifyOrderTest, PriceOnlyOrQuantityOnlyIsFine) {
    EXPECT_NO_THROW(ModifyOrder(1, 100, std::nullopt));
    EXPECT_NO_THROW(ModifyOrder(1, std::nullopt, 10));
}

// =============================================================================
// 2. Fixture tests: TEST_F(FixtureClass, TestName)
//    Use these when many tests share the same starting state. gtest builds a
//    brand-new fixture object for every TEST_F, so tests can't affect each other.
// =============================================================================

class OrderBookTest : public ::testing::Test {
protected:
    // Members are created in this order, so `book` exists before `engine` binds to it.
    OrderBook book;
    MatchingEngine engine{book};

    // Runs before each TEST_F. (There's also TearDown() for cleanup after each one.)
    void SetUp() override {
        // Bids: 100 -> [#1:10, #2:20, #4:10] (total 40),  99 -> [#3:50]
        engine.submit(NewOrder(1, Side::Buy, OrderType::Limit, 100, 10));
        engine.submit(NewOrder(2, Side::Buy, OrderType::Limit, 100, 20));
        engine.submit(NewOrder(3, Side::Buy, OrderType::Limit, 99, 50));
        engine.submit(NewOrder(4, Side::Buy, OrderType::Limit, 100, 10));

        // Sells: 101 -> [#5:40, #7:80] (total 120),  102 -> [#8:50],  105 -> [#6:500]
        engine.submit(NewOrder(5, Side::Sell, OrderType::Limit, 101, 40));
        engine.submit(NewOrder(6, Side::Sell, OrderType::Limit, 105, 500));
        engine.submit(NewOrder(7, Side::Sell, OrderType::Limit, 101, 80));
        engine.submit(NewOrder(8, Side::Sell, OrderType::Limit, 102, 50));
    }
};

TEST_F(OrderBookTest, InitialBookState) {
    EXPECT_EQ(book.bestBidPrice(), 100u);
    EXPECT_EQ(book.bestSellPrice(), 101u);

    // Compare whole containers in one go. Wrap braced initializers in
    // parentheses, or the commas inside them confuse the macro.
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 40}, {99, 50}}));
    EXPECT_EQ(book.getDepth(Side::Sell, 2), (Depth{{101, 120}, {102, 50}}));
    EXPECT_EQ(engine.getTrades(),std::vector<Trade>{});
}

// --- Lookup by id: orderExists / getOrder / getOrderIt ---

TEST_F(OrderBookTest, LookupFindsRestingOrder) {
    EXPECT_TRUE(book.orderExists(3));

    Order* order = book.getOrder(3);
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->getOrderId(), 3u);
    EXPECT_EQ(order->getSide(), Side::Buy);
    EXPECT_EQ(order->getPrice(), 99u);
    EXPECT_EQ(order->getRemainingQuantity(), 50u);

    auto it = book.getOrderIt(3);
    ASSERT_TRUE(it.has_value());
    EXPECT_EQ(&**it, order);   // iterator and pointer refer to the same stored order
}

TEST_F(OrderBookTest, LookupMissingIdReturnsEmpty) {
    EXPECT_FALSE(book.orderExists(999));
    EXPECT_EQ(book.getOrder(999), nullptr);
    EXPECT_FALSE(book.getOrderIt(999).has_value());
}

// --- Best order on each side: best price, then earliest arrival ---

TEST_F(OrderBookTest, BestBidOrderIsFirstInQueueAtBestPrice) {
    Order* best = book.bestBidOrder();
    ASSERT_NE(best, nullptr);
    EXPECT_EQ(best->getOrderId(), 1u);   // #1, #2, #4 all at 100; #1 arrived first
}

TEST_F(OrderBookTest, BestSellOrderIsFirstInQueueAtBestPrice) {
    Order* best = book.bestSellOrder();
    ASSERT_NE(best, nullptr);
    EXPECT_EQ(best->getOrderId(), 5u);   // #5 and #7 at 101; #5 arrived first
}

TEST_F(OrderBookTest, BestOrderMovesToNextInQueueWhenFrontLeaves) {
    book.removeOrder(1);
    book.removeOrder(5);

    ASSERT_NE(book.bestBidOrder(), nullptr);
    ASSERT_NE(book.bestSellOrder(), nullptr);
    EXPECT_EQ(book.bestBidOrder()->getOrderId(), 2u);
    EXPECT_EQ(book.bestSellOrder()->getOrderId(), 7u);
}

// Plain TEST: needs an *empty* book, so the fixture's setup would get in the way.
TEST(EmptyOrderBookTest, QueriesReturnEmpty) {
    OrderBook book;

    EXPECT_EQ(book.bestBidPrice(), std::nullopt);
    EXPECT_EQ(book.bestSellPrice(), std::nullopt);
    EXPECT_EQ(book.bestBidOrder(), nullptr);
    EXPECT_EQ(book.bestSellOrder(), nullptr);
    EXPECT_FALSE(book.orderExists(1));
    EXPECT_TRUE(book.getDepth(Side::Buy, 5).empty());
}

TEST_F(OrderBookTest, AddingBidOrders) {
    Order order(123, Side::Buy, OrderType::Limit, 100, 10);
    book.addOrder(order);

    EXPECT_TRUE(book.orderExists(123));
    EXPECT_EQ(book.getDepth(Side::Buy, 1), (Depth{{100, 50}}));
}

TEST_F(OrderBookTest, AddingSellOrders) {
    Order order(124, Side::Sell, OrderType::Limit, 103, 5);
    book.addOrder(order);

    EXPECT_TRUE(book.orderExists(124));
    EXPECT_EQ(book.getDepth(Side::Sell, 3), (Depth{{101, 120}, {102, 50}, {103, 5}}));
}

TEST_F(OrderBookTest, CrossingBuyFillsInTimePriority) {
    // Buy 50 @ 101 -> takes all 40 from #5 (first in line), then 10 from #7.
    engine.submit(NewOrder(200, Side::Buy, OrderType::Limit, 101, 50));

    EXPECT_FALSE(book.orderExists(5));
    Order* seven = book.getOrder(7);
    ASSERT_NE(seven, nullptr);           // stop here if null, so the next line can't crash
    EXPECT_EQ(seven->getRemainingQuantity(), 70u);
    EXPECT_FALSE(book.orderExists(200)); // fully filled, so nothing rests
}


TEST_F(OrderBookTest, CancelRemovesOrderAndEmptyLevel) {
    engine.submit(CancelOrder{3});

    EXPECT_FALSE(book.orderExists(3));
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 40}}));
}

TEST_F(OrderBookTest, CancelNonExistingOrderThrows) {
    EXPECT_THROW(engine.submit(CancelOrder{99}), std::invalid_argument);

    // book is untouched
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 40}, {99, 50}}));
}


TEST_F(OrderBookTest, SubmittingDuplicateIdThrows) {
    EXPECT_THROW(engine.submit(NewOrder(1, Side::Buy, OrderType::Limit, 98, 5)),
                 std::invalid_argument);
}

TEST_F(OrderBookTest, FillingWithMarket) {
    engine.submit(NewOrder(200, Side::Sell, OrderType::Market, std::nullopt, 100));

    EXPECT_FALSE(book.orderExists(200));
    EXPECT_EQ(book.getDepth(Side::Buy, 5), Depth{});
}

TEST_F(OrderBookTest, TradesWithMarket) {
    const std::vector<Trade>& trades = engine.getTrades();

    engine.submit(NewOrder(9, Side::Sell, OrderType::Limit, 100, 30));
    engine.submit(NewOrder(10, Side::Sell, OrderType::Market, std::nullopt, 40));

    std::vector<Trade> expectedTrades = {
        {1, 9, 100, 10},
        {2, 9, 100, 20},
        {4, 10, 100, 10},
        {3, 10, 99, 30}
    };
    EXPECT_EQ(trades,expectedTrades);
}

TEST_F(OrderBookTest, TradesWithPartialFill) {
    const std::vector<Trade>& trades = engine.getTrades();

    engine.submit(NewOrder(9, Side::Sell, OrderType::Limit, 100, 10));
    engine.submit(NewOrder(10, Side::Sell, OrderType::Limit, 100, 40));

    std::vector<Trade> expectedTrades = {
        {1, 9, 100, 10},
        {2, 10, 100, 20},
        {4, 10, 100, 10}
    };
    EXPECT_EQ(trades,expectedTrades);
}

TEST_F(OrderBookTest, ModifyOrderException) {
    EXPECT_THROW(engine.submit(ModifyOrder(999, 100, 10)), std::invalid_argument); // invalid id
    EXPECT_THROW(engine.submit(ModifyOrder(999, std::nullopt, std::nullopt)), std::invalid_argument);
    EXPECT_THROW(engine.submit(ModifyOrder(999, 0, std::nullopt)), std::invalid_argument); // invalid qty
    EXPECT_THROW(engine.submit(ModifyOrder(999, 0, 10)), std::invalid_argument); // invalid qty
    EXPECT_THROW(engine.submit(ModifyOrder(999, 100, 0)), std::invalid_argument); // invalid price

    // book is untouched
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 40}, {99, 50}}));
    EXPECT_EQ(book.getDepth(Side::Sell, 5), (Depth{{101, 120}, {102, 50}, {105, 500}}));
}

TEST_F(OrderBookTest, ModifyOrderFill) {
    // Raising #3's price to 101 crosses the spread: takes 40 from #5, then 10 from #7.
    engine.submit(ModifyOrder(3, 101, std::nullopt));

    EXPECT_EQ(engine.getTrades(), (std::vector<Trade>{{5, 3, 101, 40}, {7, 3, 101, 10}}));
    EXPECT_FALSE(book.orderExists(3));   // fully filled, so nothing rests
    EXPECT_FALSE(book.orderExists(5));
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 40}}));
    EXPECT_EQ(book.getDepth(Side::Sell, 1), (Depth{{101, 70}}));
}

TEST_F(OrderBookTest, MarketFullBuy) {
    // The sell side holds 670 in total; the 30 left over must not rest in the book.
    engine.submit(NewOrder(200, Side::Buy, OrderType::Market, std::nullopt, 700));

    EXPECT_EQ(engine.getTrades(), (std::vector<Trade>{
        {5, 200, 101, 40},
        {7, 200, 101, 80},
        {8, 200, 102, 50},
        {6, 200, 105, 500}
    }));
    EXPECT_EQ(book.getDepth(Side::Sell, 5), Depth{});
    EXPECT_FALSE(book.orderExists(200));
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 40}, {99, 50}}));
}

TEST_F(OrderBookTest, LimitFullBuyAtPriceLevel) {
    // Exactly the 120 available at 101: that level disappears, and 102 is next.
    engine.submit(NewOrder(200, Side::Buy, OrderType::Limit, 101, 120));

    EXPECT_EQ(engine.getTrades(), (std::vector<Trade>{{5, 200, 101, 40}, {7, 200, 101, 80}}));
    EXPECT_EQ(book.getDepth(Side::Sell, 5), (Depth{{102, 50}, {105, 500}}));
    EXPECT_FALSE(book.orderExists(200));
    EXPECT_EQ(book.bestBidPrice(), 100u);
}

TEST_F(OrderBookTest, LimitSweepsLevelsAndRestsRemainder) {
    // Buy 200 @ 102 -> 120 at 101, 50 at 102, and the last 30 rest as the new best bid.
    engine.submit(NewOrder(200, Side::Buy, OrderType::Limit, 102, 200));

    EXPECT_EQ(engine.getTrades(), (std::vector<Trade>{
        {5, 200, 101, 40},
        {7, 200, 101, 80},
        {8, 200, 102, 50}
    }));
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{102, 30}, {100, 40}, {99, 50}}));
    EXPECT_EQ(book.getDepth(Side::Sell, 5), (Depth{{105, 500}}));
}

// --- Modify. The quantity in a ModifyOrder is the order's new *total* size,
//     including whatever has already been filled. ---

TEST_F(OrderBookTest, ModifyPriceMovesOrderToNewLevel) {
    engine.submit(ModifyOrder(3, 98, std::nullopt));

    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 40}, {98, 50}}));
    ASSERT_NE(book.getOrder(3), nullptr);
    EXPECT_EQ(book.getOrder(3)->getPrice(), 98u);
}

TEST_F(OrderBookTest, ModifyPriceJoinsBackOfQueue) {
    engine.submit(ModifyOrder(3, 100, std::nullopt));
    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 90}}));

    // The 40 already waiting at 100 trade before #3 does.
    engine.submit(NewOrder(200, Side::Sell, OrderType::Limit, 100, 45));
    EXPECT_EQ(engine.getTrades(), (std::vector<Trade>{
        {1, 200, 100, 10},
        {2, 200, 100, 20},
        {4, 200, 100, 10},
        {3, 200, 100, 5}
    }));
}

TEST_F(OrderBookTest, ModifyQuantityUpLosesPriority) {
    engine.submit(ModifyOrder(1, std::nullopt, 25));

    EXPECT_EQ(book.getDepth(Side::Buy, 1), (Depth{{100, 55}}));
    ASSERT_NE(book.getOrder(1), nullptr);
    EXPECT_EQ(book.getOrder(1)->getRemainingQuantity(), 25u);
    EXPECT_EQ(book.bestBidOrder()->getOrderId(), 2u);
}

TEST_F(OrderBookTest, ModifyQuantityDownKeepsPriority) {
    engine.submit(ModifyOrder(1, std::nullopt, 6));

    EXPECT_EQ(book.getDepth(Side::Buy, 1), (Depth{{100, 36}}));
    EXPECT_EQ(book.bestBidOrder()->getOrderId(), 1u);
    EXPECT_EQ(book.bestBidOrder()->getRemainingQuantity(), 6u);
}

TEST_F(OrderBookTest, ModifyQuantityDownIsNotAFill) {
    engine.submit(ModifyOrder(1, std::nullopt, 6));

    ASSERT_NE(book.getOrder(1), nullptr);
    EXPECT_EQ(book.getOrder(1)->getOriginalQuantity(), 6u);
    EXPECT_EQ(book.getOrder(1)->getFilledQuantity(), 0u);
}

TEST_F(OrderBookTest, ModifyToSameQuantityTwiceChangesNothing) {
    engine.submit(ModifyOrder(1, std::nullopt, 6));
    engine.submit(ModifyOrder(1, std::nullopt, 6));

    ASSERT_NE(book.getOrder(1), nullptr);
    EXPECT_EQ(book.getOrder(1)->getRemainingQuantity(), 6u);
    EXPECT_EQ(book.getDepth(Side::Buy, 1), (Depth{{100, 36}}));
}

TEST_F(OrderBookTest, ModifyQuantityDownRepeatedly) {
    engine.submit(ModifyOrder(1, std::nullopt, 6));
    engine.submit(ModifyOrder(1, std::nullopt, 4));

    ASSERT_NE(book.getOrder(1), nullptr);
    EXPECT_EQ(book.getOrder(1)->getRemainingQuantity(), 4u);
    EXPECT_EQ(book.getDepth(Side::Buy, 1), (Depth{{100, 34}}));
}

TEST_F(OrderBookTest, ModifyPartiallyFilledQuantity) {
    engine.submit(NewOrder(200, Side::Sell, OrderType::Limit, 100, 4)); // #1: 4 of 10 filled
    engine.submit(ModifyOrder(1, std::nullopt, 8));

    ASSERT_NE(book.getOrder(1), nullptr);
    EXPECT_EQ(book.getOrder(1)->getRemainingQuantity(), 4u);   // 8 total - 4 filled
    EXPECT_EQ(book.getDepth(Side::Buy, 1), (Depth{{100, 34}}));
}

TEST_F(OrderBookTest, ModifyPartiallyFilledPriceKeepsRemaining) {
    engine.submit(NewOrder(200, Side::Sell, OrderType::Limit, 100, 4)); // #1: 6 left
    engine.submit(ModifyOrder(1, 98, std::nullopt));

    EXPECT_EQ(book.getDepth(Side::Buy, 5), (Depth{{100, 30}, {99, 50}, {98, 6}}));
}

TEST_F(OrderBookTest, ModifyQuantityToFilledAmountRemovesOrder) {
    engine.submit(NewOrder(200, Side::Sell, OrderType::Limit, 100, 4)); // #1: 4 of 10 filled
    engine.submit(ModifyOrder(1, std::nullopt, 4));

    EXPECT_FALSE(book.orderExists(1));
    EXPECT_EQ(book.getDepth(Side::Buy, 1), (Depth{{100, 30}}));
}

// =============================================================================
// 3. Randomized tests: send the same random requests to the real engine and to a
//    deliberately simple, slow one, and check that they always agree.
// =============================================================================

class SimpleBook {
public:
    struct Resting {
        OrderID id;
        Side side;
        Price price;
        Quantity total;
        Quantity filled;
    };

    std::vector<Resting> orders;   // oldest first, so position is time priority
    std::vector<Trade> trades;

    void add(const NewOrder& req) {
        bool isMarket = req.orderType == OrderType::Market;
        matchThenRest({req.id, req.side, req.price.value_or(0), req.quantity, 0}, isMarket);
    }

    void cancel(OrderID id) { orders.erase(find(id)); }

    void modify(const ModifyOrder& req) {
        auto it = find(req.id);
        Resting changed = *it;
        changed.price = req.price.value_or(it->price);
        changed.total = req.quantity.value_or(it->total);

        if (changed.total <= changed.filled) {
            orders.erase(it);
        } else if (changed.price == it->price && changed.total <= it->total) {
            *it = changed;         // keeps its place in the queue
        } else {
            orders.erase(it);
            matchThenRest(changed, false);
        }
    }

    Depth depth(Side side) const {
        std::map<Price, Quantity> levels;
        for (const Resting& o : orders)
            if (o.side == side) levels[o.price] += o.total - o.filled;
        if (side == Side::Buy) return Depth(levels.rbegin(), levels.rend());
        return Depth(levels.begin(), levels.end());
    }

private:
    std::vector<Resting>::iterator find(OrderID id) {
        return std::find_if(orders.begin(), orders.end(),
                            [id](const Resting& o) { return o.id == id; });
    }

    void matchThenRest(Resting taker, bool isMarket) {
        while (taker.filled < taker.total) {
            // Scan everything for the best price; strict comparison keeps the oldest on ties.
            auto best = orders.end();
            for (auto it = orders.begin(); it != orders.end(); ++it) {
                if (it->side == taker.side) continue;
                bool buying = taker.side == Side::Buy;
                bool crosses = isMarket || (buying ? it->price <= taker.price : it->price >= taker.price);
                if (!crosses) continue;
                if (best == orders.end() ||
                    (buying ? it->price < best->price : it->price > best->price)) best = it;
            }
            if (best == orders.end()) break;

            Quantity fill = std::min(taker.total - taker.filled, best->total - best->filled);
            trades.push_back({best->id, taker.id, best->price, fill});
            taker.filled += fill;
            best->filled += fill;
            if (best->filled == best->total) orders.erase(best);
        }
        if (!isMarket && taker.filled < taker.total) orders.push_back(taker);
    }
};

// Stops at the first disagreement. The seed is fixed, so a failure is reproducible.
void compareWithSimpleBook(unsigned seed, bool withModifies) {
    std::mt19937 rng(seed);
    auto random = [&rng](unsigned low, unsigned high) {
        return low + static_cast<unsigned>(rng() % (high - low + 1));
    };

    OrderBook book;
    MatchingEngine engine{book};
    SimpleBook simple;
    OrderID nextId = 1;

    for (int step = 0; step < 2000; step++) {
        SCOPED_TRACE("seed " + std::to_string(seed) + ", step " + std::to_string(step));
        size_t tradesBefore = simple.trades.size();
        unsigned action = random(1, 100);

        if (simple.orders.empty() || action <= 60) {
            bool isMarket = random(1, 10) == 1;
            NewOrder req(nextId++,
                         random(0, 1) ? Side::Buy : Side::Sell,
                         isMarket ? OrderType::Market : OrderType::Limit,
                         isMarket ? std::nullopt : std::optional<Price>(random(95, 105)),
                         random(1, 50));
            simple.add(req);
            engine.submit(req);
        } else {
            OrderID id = simple.orders[random(0, simple.orders.size() - 1)].id;
            if (withModifies && action <= 80) {
                unsigned fields = random(1, 3);   // 1: price, 2: quantity, 3: both
                ModifyOrder req(id,
                                fields != 2 ? std::optional<Price>(random(95, 105)) : std::nullopt,
                                fields != 1 ? std::optional<Quantity>(random(1, 50)) : std::nullopt);
                simple.modify(req);
                engine.submit(req);
            } else {
                simple.cancel(id);
                engine.submit(CancelOrder{id});
            }
        }

        ASSERT_EQ(book.getDepth(Side::Buy, 100), simple.depth(Side::Buy));
        ASSERT_EQ(book.getDepth(Side::Sell, 100), simple.depth(Side::Sell));
        ASSERT_EQ(engine.getTrades().size(), simple.trades.size());
        for (size_t i = tradesBefore; i < simple.trades.size(); i++)
            ASSERT_EQ(engine.getTrades()[i], simple.trades[i]);
    }

    // Every order left over must match individually, not just in the level totals.
    for (const SimpleBook::Resting& expected : simple.orders) {
        Order* order = book.getOrder(expected.id);
        ASSERT_NE(order, nullptr);
        EXPECT_EQ(order->getRemainingQuantity(), expected.total - expected.filled);
    }
}

TEST(RandomizedTest, AddCancelMatchAgreesWithSimpleBook) {
    for (unsigned seed = 1; seed <= 10; seed++)
        ASSERT_NO_FATAL_FAILURE(compareWithSimpleBook(seed, false));
}

TEST(RandomizedTest, WithModifiesAgreesWithSimpleBook) {
    for (unsigned seed = 1; seed <= 10; seed++)
        ASSERT_NO_FATAL_FAILURE(compareWithSimpleBook(seed, true));
}
