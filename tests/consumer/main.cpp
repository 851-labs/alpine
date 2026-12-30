#include <alpine/history.hpp>

struct Counter {
    int value = 0;
    template<class View>
    Counter next(const View&, int input) const { return {value + input}; }
};

int main() {
    alpine::History<alpine::World<int, Counter>> prediction(2);
    prediction.step(2);
    prediction.step(3);
    if (!prediction.correct(0, 4)) return 1;
    return prediction.current().get<Counter>().value == 7 ? 0 : 2;
}
