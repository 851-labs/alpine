#ifdef NDEBUG
#undef NDEBUG
#endif
#include <alpine/raster.hpp>
#include <cassert>
int main() {
    alpine::Raster image(100,100);
    image.begin({});
    auto center = [&] { return image.pixels[5050]; };
    image.triangle({-1,-1,2},{0,1,2},{1,-1,2},1);
    image.triangle({-1,-1,3},{1,-1,3},{0,1,3},2);
    assert(center()==1);
    image.triangle({-1,-1,-1},{1,-1,-1},{0,1,-1},3);
    assert(center()==1);
    image.triangle({-1,-1,1},{1,-1,1},{0,1,-.2},4);
    assert(center()==4);
    image.begin({},5);
    assert(center()==5);
}
