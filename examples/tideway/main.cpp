#include "hud.hpp"
#include "recording.hpp"
#include "../common/player.hpp"

struct Tideway {
    using Run=tideway::Run;
    static constexpr auto title="Tideway";
    static constexpr int limit=600;
    static bool finished(const Run& run) { return run.won(); }
    static auto tape(std::uint64_t t) { return tideway::recorded(t); }
    static tideway::Command control(sample::Keys k) {
        return {k.side,k.forward,k.orbit,k.jump,k.reset};
    }
    static void render(alpine::Raster& screen,const Run& run,bool replay) {
        tideway::draw(screen,run);
        tideway::overlay(screen,run,replay);
    }
};
int main(int argc,char** argv) {
    return sample::Player<Tideway>{}.main(argc,argv);
}
