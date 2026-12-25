#include <chrono>
#include "book_types.hpp"
#include "engine.hpp"
#include "order.hpp"
#include "orderbook.hpp"
#include "ordertype.hpp"

struct Workload {
    std::string name;
    std::vector<Request> setup;   // fills the book, not timed
    std::vector<Request> timed;
};

double averageNs(const Workload& w) {
    OrderBook book;
    MatchingEngine engine{book};
    for (const Request& r : w.setup) engine.submit(r);

    auto start = std::chrono::steady_clock::now();
    for (const Request& r : w.timed) engine.submit(r);
    std::chrono::duration<double, std::nano> elapsed = std::chrono::steady_clock::now() - start;
    return elapsed.count() / w.timed.size();
}