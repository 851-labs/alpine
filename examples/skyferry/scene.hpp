#pragma once
#include "game.hpp"
#include "../common/font.hpp"
#include "../common/geometry.hpp"

namespace skyferry {
using sample::Color;
using sample::mix;
using sample::tau;
constexpr Color night=0x201d42, steel=0x393765, coral=0xff583c, mint=0x5affee;
constexpr Color white=0xfff3da, yellow=0xffb82f;
struct Scene : sample::Geometry {
    using Geometry::Geometry;

    void sky() {
        int w=image.width,h=image.height;
        for(int y=0;y<h;++y) {
            double t=double(y)/h;
            Color base=t<.42 ? mix(0x595198,0xffa788,t/.42) : mix(0xffa788,0xffde93,(t-.42)*2.4);
            auto row=image.pixels.begin()+w*y;
            std::fill(row,row+w,base);
            double dy=t-.275;
            for(int x=w/2;x<w;++x) {
                double dx=(x-.765*w)/h;
                double rr=dx*dx+dy*dy;
                if(rr<.012 && (t<.30 || (y%11)>1)) row[x]=0xfff4bb;
                else if(rr<.09) row[x]=mix(base,0xffbd86,.8*(1-rr/.09));
            }
        }
        // Thin bands of cloud, with the horizon below the elevated docks.
        for(int i=0;i<110;++i) {
            double x=random()*98-52,z=14+random()*19,y=1+random()*10;
            double r=random()*4+.6;
            Vec3 a{x,y,z};
            tri(a-Vec3{r,0,0},a+Vec3{r,0,0},a+Vec3{0,.05+random()*.14,0},0xffc8a6);
        }
        for(int i=0;i<40;++i) {
            double x=2.3*i-45, y=1+random()*6, z=16+random()*15;
            Vec3 p{x,y,z};
            Color shade=i%2 ? 0x856296 : 0x99668a;
            double width=.5+random()*.81;
            box(p-Vec3{0,10,0},{width,10,width},shade);
            for(int j=0;j<5;++j)
                box(p-Vec3{0,j*.61+.3,width+.01},{width*.76,.032,.012},i%3?0xffb883:0x9a89b4);
            if(i%3==0) {
                box(p,{.06,1.4,.06},night);
                box(p+Vec3{0,1.4,0},{.13,.08,.12},0xff7d66);
            }
        }
        for(int i=0;i<22;++i) {
            double x=i*3.7-37,z=6+random()*9,y=random()*5-2;
            Vec3 p{x,y,z};
            tube(p-Vec3{0,15,0},1.76,1.33,15,0x585286,8);
            for(int k=0;k<3;++k)
                tube(p-Vec3{0,.35+k*1.31,0},1.47,1.47,.09,k==0?0xfa856c:0x737196,8);
            tube(p,1.36,.33,.49,0x555180,8);
        }
    }

    void ellipsoid(Vec3 p,Vec3 r,Color color,int slices=12) {
        auto point=[&](int i,int j) {
            double a=tau*i/slices, f=tau*j/16.;
            return Vec3{std::sin(a)*std::cos(f),std::sin(f),std::cos(a)*std::cos(f)};
        };
        auto pos=[&](Vec3 v) { return p+Vec3{v.x*r.x,v.y*r.y,v.z*r.z}; };
        for(int j=-4;j<4;++j) for(int i=0;i<slices;++i) {
            Vec3 a=point(i,j),b=point(i+1,j),c=point(i+1,j+1),d=point(i,j+1);
            double light=(a+b+c+d).unit().dot({.65,.74,-.15});
            auto face=mix(color,night,.49*std::max(0.,.5-light));
            if(light>.82) face=mix(face,0xfff6ae,.42);
            quad(pos(a),pos(b),pos(c),pos(d),face);
        }
    }
    void airship(Vec3 p,double s) {
        ellipsoid(p,{s*2,s*.72,s*.77},0xdd5450,16);
        ellipsoid(p,{s*.88,s*.75,s*.8},0xffedbf);
        box(p-Vec3{0,.84*s,0},Vec3{.66,.22,.29}*s,night);
        for (int i=-2;i<=2;++i)
            box(p+Vec3{i*.22,-.84,-.31}*s,Vec3{.07,.08,.02}*s,yellow);
        Vec3 a=p-Vec3{1.6*s,0,0};
        tri(a,a+Vec3{-.64,1.12,0}*s,a+Vec3{.6,.37,0}*s,coral);
    }
    void link(Vec3 a,Vec3 b,double size,Color color) {
        auto frame=alpine::Basis::facing(b-a);
        auto edge=[&](int i) {return frame.world({std::sin(i*tau/7),std::cos(i*tau/7),0})*size;};
        for(int i=0;i<7;++i)
            quad(a+edge(i),b+edge(i),b+edge(i+1),a+edge(i+1),mix(color,night,i*.075));
    }
    void courier(const Run& run) {
        Vec3 feet=run.actor.body.feet();
        bool flying=!run.actor.grounded() && run.elapsed;
        double phase=run.walking ? run.stride*4.4 : 0;
        double bob=flying ? .025 : .037*std::abs(std::sin(phase));
        Vec3 hip=feet+Vec3{0,.62+bob,0};
        Vec3 head=hip+Vec3{.065,.812,0};
        // Walk on alternating feet. Lift the knees during a jump.
        for(int s : {-1,1}) {
            double swing=s*std::sin(phase);
            double lift=flying ? .12+.09*s : run.walking ? .14*std::max(0.,s*std::cos(phase)) : 0;
            double step=flying ? .24*s : .235*swing;
            double slope=run.actor.grounded() ? -run.actor.support.normal.x/run.actor.support.normal.y : 0;
            auto boot=feet+Vec3{step,.15+lift+step*slope,s*.134};
            auto knee=hip+Vec3{.084+.5*step,-.245+lift*.46,s*.12};
            link(hip,knee,.097,night);
            link(knee,boot,.086,steel);
            ellipsoid(knee,{.106,.103,.111},yellow,8);
            box(boot+Vec3{.04,0,0},{.16,.088,.11},night);
            box(boot+Vec3{.04,.066,0},{.143,.053,.11},yellow);
            auto elbow=hip+Vec3{-.08-.11*swing,.222,s*.29};
            auto hand=hip+Vec3{.07-.27*swing,.035,s*.319};
            if(flying) {
                elbow=hip+Vec3{.15,.54,s*.35};
                hand=hip+Vec3{.45,.48,s*.46};
            }
            link(hip+Vec3{0,.4,s*.19},elbow,.084,steel);
            link(elbow,hand,.092,white);
            ellipsoid(hand,{.108,.12,.1},night,8);
        }
        box(hip+Vec3{-.24,.22,0},{.135,.233,.246},coral);
        box(hip+Vec3{-.27,.28,0},{.137,.056,.25},white);
        ellipsoid(hip+Vec3{0,.23,0},{.243,.349,.26},yellow);
        tube(hip+Vec3{0,.424,0},.25,.22,.108,coral);
        auto a=hip+Vec3{-.17,.5,-.1};
        auto b=a+Vec3{-.35,.07*std::sin(time*13),0};
        auto c=b+Vec3{-.36,.085*std::cos(time*13),0};
        quad(a,b,b-Vec3{0,.105,0},a-Vec3{0,.105,0},coral);
        tri(b,b-Vec3{0,.105,0},c,0xff8543);
        ellipsoid(head,{.38,.337,.374},white,20);
        // Dark wraparound visor and two luminous eyes.
        ellipsoid(head+Vec3{.19,-.02,-.17},{.244,.19,.223},night,16);
        for (int s : {-1,1})
            ellipsoid(head+Vec3{.343+s*.067,-.01,-.314+s*.083},{.031,.071,.028},mint,8);
        tube(head+Vec3{0,.13,0},.413,.35,.063,yellow,18);
        ellipsoid(head+Vec3{0,.15,0},{.33,.233,.32},yellow,16);
        link(head+Vec3{-.19,.21,0},head+Vec3{-.28,.5,0},.018,night);
        ellipsoid(head+Vec3{-.28,.5,0},{.059,.059,.059},coral,8);
    }

    void ramp(const alpine::Terrain& scene) {
        for(const auto& face : scene.ground) tri(face.a,face.b,face.c,0xeaa862);
        for (double z : {-3.,3.}) {
            Vec3 a{0,0,z},b{6,3,z},thick{0,.5,0};
            quad(a,b,b-thick,a-thick,steel);
            link(a-Vec3{0,.28,0},b-Vec3{0,.28,0},.05,yellow);
        }
        for (int i=0;i<12;++i) {
            Vec3 p{i*.5,i*.25+.01,0},d{.022,.011,0};
            Vec3 z{0,0,3};
            quad(p-z,p+z,p+z+d,p-z+d,0xba724d);
            if (i%3==1) for(int s : {-1,1}) {
                auto a=p+Vec3{.32,.18,0},b=p+Vec3{-.13,-.045,.55*s};
                auto w=Vec3{.16,.08,0};
                quad(a,b,b+w,a+w,white);
            }
        }
    }

    void deck(const alpine::Box& shape,bool moving) {
        Vec3 mid=(shape.low+shape.high)*.5,half=(shape.high-shape.low)*.5;
        Vec3 p{mid.x,shape.high.y,mid.z};
        box(mid,half,moving?0x244970:steel);
        box(p-Vec3{0,.04,0},{half.x+.01,.05,half.z+.01},moving?mint:0xf9c475);
        box(p,{half.x-.11,.015,half.z-.12},moving?0x3788a1:0xe9aa67);
        if (moving) {
            for(int i=-1;i<=1;++i)
                box(p+Vec3{1.12*i,-.25,-2},{.35,.055,.017},mint);
            for(int i : {-1,1}) for(int j : {-1,1}) {
                auto root=p+Vec3{1.47*i,-.79,1.42*j};
                tube(root,.27,.48,.44,steel);
                tube(root,.29,.29,.095,mint);
                tube(root-Vec3{0,.32+.11*std::sin(time*20+i),0},.04,.21,.36,0x7ad9ff);
            }
        } else {
            for(int i : {-1,1}) {
                Vec3 at=p+Vec3{(half.x-.51)*i,0,1.47};
                tube(at-Vec3{0,13,0},.53,.48,12.63,steel,8);
                for(int k=0;k<5;++k)
                    tube(at-Vec3{0,2.+k*1.8,0},.63,.63,.17,coral,8);
            }
            if (shape.id==3) {
                for (int i : {-1,1}) {
                    Vec3 post{21.5,4.5,1.84*i};
                    box(post+Vec3{0,1.52,0},{.081,1.52,.081},steel);
                    box(post+Vec3{0,3.01,0},{.15,.15,.15},mint);
                }
                box({21.5,7.48,0},{.04,.042,1.76},mint);
                for (int i=0;i<10;++i)
                    box({21.5,4.53,(i-4.5)*.32},{.14,.01,.16},i%2?white:steel);
            }
        }
    }

    void draw(const Run& run) {
        image.begin(camera);
        sky();
        airship({-5+.52*time,6.3,13},1.33);
        airship({18+.6*time,8.7,17},1.65);
        airship({27+.47*time,9,10},.96);
        auto scene=level(run.tick());
        for (const auto& pad : scene.solids) deck(pad,false);
        deck(scene.platforms.front().start,true);
        ramp(scene);
        auto feet=run.actor.body.feet();
        if (run.actor.grounded() || !run.elapsed) {
            double slope=run.actor.grounded() ? -run.actor.support.normal.x/run.actor.support.normal.y : 0;
            auto point=[&](int i) {
                double x=.47*std::cos(i*tau/20);
                return feet+Vec3{x,x*slope+.043,.33*std::sin(i*tau/20)};
            };
            for(int i=0;i<20;++i) tri(feet+Vec3{0,.043,0},point(i),point(i+1),0x735068);
        }
        courier(run);
    }
};
}
