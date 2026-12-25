#pragma once
#include "order.hpp"
#include "ordertype.hpp"
#include "types.hpp"
#include "orderbook.hpp"
#include "shared.hpp"

// matching engine determines when an incoming order can execute against them.
class MatchingEngine {
public:
    MatchingEngine(OrderBook& book) : book_{book} {}

    void submit(Request req) {  
        std::visit(overloaded {
            [this](NewOrder order) {
                if (book_.orderExists(order.id)) {
                    throw std::invalid_argument("Order already exists, cannot submit an existing order");
                }
                Order newOrder = Order(order);
                match(newOrder);
                addOrderToBook(newOrder);
            },

            [this](ModifyOrder modifyOrder) {
                OrderID id = modifyOrder.id;
                Order* order = book_.getOrder(id);
                if (!order) {
                    throw std::invalid_argument("Order does not exists, cannot modify it.");
                }
                Price oldPrice = order->getPrice();
                Price newPrice = modifyOrder.price.value_or(oldPrice);
                Quantity newQuantity = modifyOrder.quantity.value_or(order->getOriginalQuantity());
                
                if (newQuantity <= order->getFilledQuantity()) {
                    book_.removeOrder(id);
                }
                // if price change, run match()
                else if (oldPrice != newPrice) {
                    Order newOrder = *order;
                    newOrder.setPrice(newPrice);
                    newOrder.setQuantity(newQuantity);
                    book_.removeOrder(id);
                    match(newOrder);
                    addOrderToBook(newOrder);
                } else {
                    book_.updateOrderQty(id, newQuantity);
                }
            },
            [this](CancelOrder cancelOrder) {
                if (!book_.orderExists(cancelOrder.id)) {
                    throw std::invalid_argument("Order does not exists, cannot cancel it.");
                }
                book_.removeOrder(cancelOrder.id);
            }
        }, req);
    }

    void match(Order& taker) {
        while (taker.getRemainingQuantity() > 0) {
            Order* maker = (taker.getSide() == Side::Buy) ? book_.bestSellOrder() : book_.bestBidOrder();
            if (!maker || !crosses(taker, *maker)) break;

            Quantity fill = std::min(maker->getRemainingQuantity(), taker.getRemainingQuantity());
            trades_.push_back({ maker->getOrderId(),
                                taker.getOrderId(),
                                maker->getPrice(),
                                fill});

            taker.fill(fill);
            book_.removeOrderQuantity(maker->getOrderId(), fill);
        }
    }

    bool crosses(Order& taker, Order& maker) {
        if (taker.getOrderType() == OrderType::Market) return true;
        Price tprice = taker.getPrice();
        Price mprice = maker.getPrice();
        return (taker.getSide() == Side::Buy) ? tprice >= mprice : tprice <= mprice ;
    }

    void addOrderToBook(Order& taker) {
        if (taker.getRemainingQuantity() <= 0) return;
        if (taker.getOrderType() != OrderType::Limit) return;

        book_.addOrder(taker);
    }

    const std::vector<Trade>& getTrades() const { return trades_; }

    
private:
    OrderBook& book_;
    std::vector<Trade> trades_;

    void fillModifyOrderPriceQuantity(ModifyOrder mOrder, Order& order) {
        if (!mOrder.price.has_value())
            mOrder.price = order.getPrice();
        if (!mOrder.quantity.has_value())
            mOrder.quantity = order.getOriginalQuantity();
    }
};