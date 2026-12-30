#include "recording.hpp"
#include <iostream>

int main() try {
    using namespace orbit;
    Session session;
    features::trace(std::cout, session.rules);
    while (!finished(session.game)) {
        auto input = session.step(recorded(session.tick()));
        features::trace(std::cout, session.rules, input);
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 2;
}
