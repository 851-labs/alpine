#pragma once
#include "../common/font.hpp"
#include "scene.hpp"

namespace tideway {
inline std::string clock_text(std::uint64_t ticks) {
    auto cs=ticks*100/60;
    return std::to_string(cs/100)+"."+(cs%100<10 ? "0" : "")+std::to_string(cs%100);
}

inline void overlay(alpine::Raster& canvas, const Run& run, bool demo) {
    using sample::text;
    const unsigned light = 0xffffef, mint = 0x6cf5d9;
    int w = canvas.width, h = canvas.height;
    auto panel=[&](int x,int y,int width,int height) {
        canvas.rect(x+4,y,width-8,height,ink);
        canvas.rect(x,y+4,width,height-8,ink);
    };
    panel(20,18,demo ? 215 : 122,38);
    canvas.rect(29,27,5,20,gold);
    text(canvas,45,30,"TIDEWAY",2,light);
    if (demo) text(canvas,147,30,"REPLAY",2,mint);
    int n=int(course().pads.size());
    panel(w-224,18,204,38);
    text(canvas,w-210,30,"GATES",2,mint);
    text(canvas,w-138,30,std::to_string(run.gates)+"/"+std::to_string(n),2,light);
    for(int i=0;i<n;++i)
        canvas.rect(w-90+i*54/n,29,54/n-2,16,i<run.gates ? gold : 0x41607b);
    if (!run.tick() && !demo) {
        panel(88,h-64,w-176,42);
        text(canvas,111,h-50,"WASD MOVE    SPACE JUMP    Q/E CAMERA    R REPLAY    ESC EXIT",2,light);
    } else if (run.won()) {
        panel(w/2-186,74,372,100);
        text(canvas,w/2-143,92,"FINISH  "+clock_text(run.tick())+" S",3,gold);
        std::string msg = std::to_string(run.falls)+" RESETS    ENTER TO PLAY";
        text(canvas,w/2-int(msg.size())*6,138,msg,2,light);
    } else {
        panel(20,h-54,130,34);
        text(canvas,33,h-44,clock_text(run.tick())+" S",2,light);
        if (run.falls) {
            panel(w-162,h-54,142,34);
            text(canvas,w-148,h-44,"RESETS "+std::to_string(run.falls),2,light);
        }
    }
}
}
