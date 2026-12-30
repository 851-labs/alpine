#pragma once
#include "game.hpp"
#include <alpine/raster.hpp>

namespace tideway {
using Color = std::uint32_t;
constexpr double tau = 6.283185307179586;
constexpr double sea = -4.5;
constexpr Color ivory=0xffefc6, teal=0x106177, ink=0x183553, red=0xf54e2a, gold=0xffbc23;

inline Color mix(Color a,Color b,double t) {
    t=std::clamp(t,0.,1.);
    auto channel=[&](int shift) {
        unsigned x=(a>>shift)&255, y=(b>>shift)&255;
        return unsigned(x*(1-t)+y*t+.5)<<shift;
    };
    return channel(16)|channel(8)|channel(0);
}

struct Scene {
    alpine::Raster& image;
    alpine::Camera camera;
    double time;
    unsigned seed=1128;
    double random() { seed=1664525u*seed+1013904223u; return (seed>>8)/16777216.; }

    Color haze(Vec3 p,Color c) const {
        double d=camera.view(p).z;
        return mix(c,0xd1e6de,std::min(.87,(d-16)*.010));
    }
    void tri(Vec3 a,Vec3 b,Vec3 c,Color color) {
        image.triangle(a,b,c,haze((a+b+c)/3,color));
    }
    void quad(Vec3 a,Vec3 b,Vec3 c,Vec3 d,Color color) {
        color=haze((a+c)*.5,color);
        image.triangle(a,b,c,color);
        image.triangle(a,c,d,color);
    }
    void box(Vec3 p,Vec3 half,Color color) {
        Vec3 x{half.x,0,0},y{0,half.y,0},z{0,0,half.z};
        quad(p-y-x-z,p-y+x-z,p+y+x-z,p+y-x-z,mix(color,ink,.29));
        quad(p-y-x+z,p-y+x+z,p+y+x+z,p+y-x+z,mix(color,ivory,.09));
        quad(p-y-x-z,p-y-x+z,p+y-x+z,p+y-x-z,mix(color,ink,.1));
        quad(p-y+x-z,p-y+x+z,p+y+x+z,p+y+x-z,mix(color,ink,.46));
        quad(p+y-x-z,p+y-x+z,p+y+x+z,p+y+x-z,color);
        quad(p-y-x-z,p-y-x+z,p-y+x+z,p-y+x-z,mix(color,ink,.65));
    }
    void tube(Vec3 base,double r,double top,double height,Color color,int sides=10) {
        Vec3 cap=base+Vec3{0,height,0};
        auto radial=[&](int i) { return Vec3{std::sin(i*tau/sides),0,std::cos(i*tau/sides)}; };
        for (int i=0;i<sides;++i) {
            Vec3 a=radial(i), b=radial(i+1);
            double shadow=.29+.32*a.x-.03*a.z;
            quad(base+a*r,base+b*r,cap+b*top,cap+a*top,mix(color,ink,shadow));
            if (top>0) tri(cap+a*top,cap+b*top,cap,color);
        }
    }
    void ellipse(Vec3 p,double x,double z,Color color) {
        auto point=[&](int i){return p+Vec3{x*std::sin(tau*i/24),0,z*std::cos(tau*i/24)};};
        for(int i=0;i<24;++i) tri(p,point(i),point(i+1),color);
    }
    void sky() {
        int w=image.width, h=image.height;
        double horizon=h*.5+camera.basis.forward.y/camera.basis.up.y*camera.focal_length(h);
        double sun=w*.34-std::atan2(camera.basis.forward.x,camera.basis.forward.z)*camera.focal_length(h);
        for (int y=0; y<h; ++y) {
            double t=(y-horizon)/h;
            Color c=t<0 ? mix(0x54bbdc,0xffeeca,std::pow(std::clamp(1.+t*3.8,0.,1.),1.6))
                        : mix(0x55d8cb,0x08649a,std::min(1.,t*1.42));
            auto row=image.pixels.begin()+y*w;
            std::fill(row,row+w,c);
            if(t>=0 || sun < -200 || sun>w+200) continue;
            for (int x=std::max(0,int(sun-h*.3));x<std::min(w,int(sun+h*.3));++x) {
                double dx=(x-sun)/h,dy=t+.109;
                double d=dx*dx+dy*dy;
                row[x]=d<.0025 ? 0xfffcd9 : mix(c,0xffdb99,.7*std::exp(-d*55));
            }
        }
    }
    void ocean() {
        for (int i=0;i<1700;++i) {
            double x=random()*106-53, z=random()*131-24, scale=random();
            double wave=std::sin(time*2+x+z);
            Vec3 p{x+.3*wave,sea,z};
            double width=.1+scale*scale*1.44;
            Vec3 a{width,0,.05}, b{0,0,.065+scale*.12};
            quad(p-a,p+b,p+a,p-b, i%6==0 ? 0xb1f7e1 : (i%3==0 ? 0x25a6b9 : 0x4bc7c7));
        }
        for (int i=0;i<58;++i) {
            double angle=i*tau/58;
            double r=97+random()*27;
            Vec3 p{r*std::sin(angle),sea,25+r*std::cos(angle)};
            double radius=8+random()*15, cap=random()*4, peak=5+random()*14;
            tube(p,radius,cap,peak,i%2?0x26728e:0x4b6697,7);
        }
    }
    void boat(double x,double z,double size,Color fabric) {
        Vec3 p{x,sea+.13*std::sin(time*2+z),z};
        auto v=[&](double u,double y){return p+Vec3{u,y,0}*size;};
        ellipse({x,sea+.01,z},size*1.7,size*.7,0x268aa2);
        quad(v(-1.5,.47),v(1.65,.47),v(.9,-.02),v(-.95,-.02),ink);
        box(v(0,1.86),Vec3{.04,1.48,.04}*size,ink);
        tri(v(-.12,3.5),v(-1.43,.65),v(-.12,.72),ivory);
        tri(v(.11,3.18),v(.11,.7),v(.77,.7),fabric);
        tri(v(.11,3.18),v(.77,.7),v(1.46,.7),mix(fabric,ink,.16));
        tri(v(0,3.56),v(0,3.25),v(.72,3.44),red);
    }
    void island(double x,double z,double size,double high,bool beacon) {
        Vec3 p{x,high,z};
        ellipse({x,sea+.03,z},size*1.34,size*1.32,0x94f2d3);
        tube({x,sea,z},size*1.21,size*.87,high-sea,0xd18360,9);
        tube(p,size*.93,size*.84,.28,0xf6be71,9);
        tube(p+Vec3{0,.28,0},size*.85,size*.78,.09,0x9ab94d,9);
        for (int i=0;i<8;++i) {
            Vec3 root=p+Vec3{std::sin(i*2.1)*size*.64,.32,std::cos(i*2.1)*size*.65};
            double h=random()*1.8+1.1;
            tube(root,.12,.1,.9,0x8e4f3e,6);
            tube(root+Vec3{0,.48,0},h*.18,.08,h,i%2?0x177864:0x2da368,7);
        }
        p.y+=.36;
        if (beacon) {
            tube(p,1.48,1.1,2,ivory);
            tube(p+Vec3{0,2,0},1.1,.97,1.2,red);
            tube(p+Vec3{0,3.2,0},.97,.73,2,ivory);
            tube(p+Vec3{0,5.2,0},1.1,1.1,.25,ink);
            tube(p+Vec3{0,5.45,0},.63,.63,1,0xffdb4d);
            tube(p+Vec3{0,6.45,0},.94,.05,.85,red);
            for(int i=0;i<6;++i)
                box(p+Vec3{.64*std::sin(i*tau/6),5.9,.64*std::cos(i*tau/6)},{.042,.54,.042},ink);
            box(p+Vec3{0,4,-.89},{.16,.35,.06},teal);
        } else {
            box(p+Vec3{0,.93,0},{1.45,.93,1.17},ivory);
            tube(p+Vec3{0,1.85,0},2.02,.02,1.23,red,6);
            box(p+Vec3{0,.68,-1.19},{.33,.68,.02},teal);
            for (int i : {-1,1}) box(p+Vec3{.92*i,1,-1.19},{.19,.28,.02},teal);
        }
    }
    void coast() {
        ocean();
        island(-12,16,4,-.6,false);
        island(14,24,5,-1.4,true);
        island(-16,46,6,-.4,true);
        island(18,52,5,0,false);
        island(1,80,9,.5,true);
        island(-10,73,5,0,false);
        boat(9,8,1.17,red);
        boat(-8,30,1.2,gold);
        boat(11,39,.94,ivory);
        boat(-9,54,1,red);
        boat(9,67,1.3,gold);
    }
    void gate(Vec3 center, bool collected, double age) {
        if (collected) {
            // Clear the sightline as the camera travels through the gate.
            if (age>=.47) return;
            for (int i=0;i<24;++i) {
                double t=i*tau/24+age;
                double r=2.05+age*3.5;
                auto p=center+Vec3{r*std::sin(t),r*std::cos(t),age*2};
                double s=.14*(1-age/.47);
                if(p.y>center.y-1.5) box(p,{s,s,s},i%2?0x54ffd6:gold);
            }
            return;
        }
        Color color=gold;
        auto point=[&](int i,double r,double z) {
            return center+Vec3{r*std::sin(i*tau/36),r*std::cos(i*tau/36),z};
        };
        for (int i=0;i<36;++i) {
            int j=i+1;
            auto rim = i%9<2 ? ivory : color;
            auto shade=[&](int segment,double r) {
                auto q=point(segment,r,0)-center;
                double height=q.y+1.55;
                return center+Vec3{q.x+.32*height,-1.535,-.37*height};
            };
            if(i<12 || i>=24)
                quad(shade(i,1.85),shade(j,1.85),shade(j,2.15),shade(i,2.15),0xd59f72);
            quad(point(i,1.95,-.08),point(j,1.95,-.08),point(j,2.15,-.08),point(i,2.15,-.08),rim);
            quad(point(i,1.87,0),point(j,1.87,0),point(j,1.95,-.08),point(i,1.95,-.08),ivory);
            quad(point(i,2.15,-.08),point(j,2.15,-.08),point(j,2.15,.18),point(i,2.15,.18),mix(color,ink,.42));
            quad(point(i,1.87,0),point(j,1.87,0),point(j,1.87,.18),point(i,1.87,.18),mix(color,ink,.36));
            quad(point(i,1.87,.18),point(j,1.87,.18),point(j,2.15,.18),point(i,2.15,.18),color);
        }
        for (int s : {-1,1}) {
            Vec3 foot=center+Vec3{s*1.55,-1.41,0};
            box(foot,{.39,.14,.34},ink);
            box(foot+Vec3{0,.19,0},{.28,.06,.23},color);
        }
        // Floating double pyramid.
        Vec3 p=center+Vec3{0,.1*std::sin(4*time),0};
        for (int i=0;i<6;++i) {
            auto v=[&](int j){return p+Vec3{.37*std::sin(j*tau/6+time*2),0,.37*std::cos(j*tau/6+time*2)};};
            tri(v(i),v(i+1),p+Vec3{0,.56,0},i%2?ivory:0xffdd55);
            tri(v(i),v(i+1),p-Vec3{0,.56,0},i%2?gold:0xf87923);
        }
    }
    void platform(const tideway_Landing& pad,int index,const Run& run) {
        double x=pad.lane, y=pad.height, z=.5*(pad.start+pad.end), l=.5*(pad.end-pad.start);
        box({x,y-.52,z},{half_width,.48,l},teal);
        box({x,y-.26,z},{half_width+.02,.05,l+.018},ivory);
        for(double at : {pad.start+1.5,pad.end-1.5})
            for (int s : {-1,1})
                tube({x+s*2.45,sea,at},.87,.62,y-1-sea,0x356784,8);
        for (int j=pad.start;j<pad.end;++j) {
            for (int i=-2;i<=2;++i) {
                Vec3 a{x+i*1.48-.732,y,j+.01}, b=a+Vec3{1.464,0,0};
                Vec3 d{0,0,.98};
                Color tile = (j*3+i+11)%4==0 ? 0xe9c291 : 0xf4d7a5;
                quad(a,b,b+d,a+d,i==0 ? 0xffe7bb : tile);
            }
        }
        for(int s : {-1,1}) {
            double side=x+s*(half_width-.11);
            box({side,y+.32,z-.25},{.11,.32,l-.75},teal);
            box({side,y+.64,z-.25},{.11,.012,l-.75},0x4abeb0);
            for (int j=pad.start+1;j<pad.end-1;j+=2)
                box({side,y+.645,double(j)},{.115,.014,.37},ivory);
            box({x+3.26*s,y+.003,z},{.055,.003,l},teal);
            for(int j : {pad.start+1,pad.end-2}) {
                box({side,y+.73,double(j)},{.045,.73,.045},ink);
                Vec3 v{side,y+1.46,double(j)};
                tri(v,v-Vec3{0,.58,0},v+Vec3{.97*s,-.23,.28*std::sin(time*4+j)},red);
            }
        }
        if (index+1<int(course().pads.size())) {
            double lane=x+std::clamp(double(course().pads[index+1].lane)-x,-2.5,2.5);
            for(int j=0;j<3;++j) for(int s : {-1,1}) {
                Vec3 a{lane,y+.01,pad.end-.34-j*.67};
                auto b=a+Vec3{.95*s,0,-.45}, d=Vec3{0,0,-.32};
                quad(a,b,b+d,a+d,red);
            }
        }
        gate({x,y+1.55,double(pad.gate)},index<run.gates, index==run.gates-1 ? dt*(run.tick()-run.last_gate) : 1.);
    }
    void marble(const Run& run) {
        auto p = run.ball.position;
        for(auto pad:course().pads) {
            if (p.z<pad.start || p.z>pad.end || std::abs(p.x-pad.lane)>half_width) continue;
            double altitude=std::max(0.,p.y-pad.height-radius);
            Vec3 shadow{p.x+.08,pad.height+.022,p.z-.02};
            ellipse(shadow,.66,.57,mix(0xb68260,0xe7bb8a,altitude*.5));
            ellipse(shadow+Vec3{0,.002,0},.49,.45,mix(0x694652,0xc38a62,altitude*.8));
        }
        auto v=[&](int a,int b) {
            double t=tau*a/40, f=tau*b/40;
            return run.roll.world({std::cos(t)*std::cos(f),std::sin(f),std::sin(t)*std::cos(f)});
        };
        for(int j=-10;j<10;++j) for(int i=0;i<40;++i) {
            auto a=v(i,j), b=v(i+1,j), c=v(i+1,j+1), d=v(i,j+1);
            Vec3 n=(a+b+c+d).unit();
            double lat=std::abs(j+.5);
            Color color=lat<.6?ink:lat<2?ivory:lat>8?gold:lat>7?ink:0xff5019;
            double light=n.dot({-.48,.78,-.4});
            color=mix(color,0x341a46,.62*std::clamp(.58-light,0.,1.));
            color=mix(color,0xffef95,std::max(0.,light)*.5);
            if(n.dot({-.35,.55,-.758})>.969) color=0xfff9d8;
            quad(p+a*radius,p+b*radius,p+c*radius,p+d*radius,color);
        }
    }
    void draw(const Run& run) {
        image.begin(camera);
        sky();
        marble(run);
        int i=0;
        for (auto pad : course().pads) platform(pad,i++,run);
        coast();
    }
};

inline void draw(alpine::Raster& screen,const Run& run) {
    Scene{screen,run.camera(),run.tick()*dt}.draw(run);
}
}
