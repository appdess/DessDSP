#pragma once
#include "Parameters.h"
#include <array>
#include <cmath>

namespace dc {
// A differential microphone model. The fixed IR contains the reference mic
// blend and cabinet. Only the *change* in radiation and path geometry is added.
// No compressor, nonlinear processing, samples or response tables are involved.
class Microphone {
    enum Shape { Bell, Low, High };
    static constexpr int bands=7, taps=4;
    struct Pattern {
        double aperture,proximity,mid,beam,treble,focus,scatter,width,height,depth;
    };
    // Independent radiation models around the original, neutral pose.
    // These are design parameters, not sampled EQ curves. Dimensions in m.
    static constexpr Pattern patterns[cabinetCount]={
        {1,1,1,1,1,1,1,.318,.315,.085},
        {1.02,.92,1.04,1.09,1.,1.,1.12,.355,.36,.078},
        {1.18,.87,.82,1.12,1.08,1.11,1.07,.341,.393,.076},
    };
    // Bank sensitivity compensation. Calibrated on our own synthesized
    // responses at two amp settings. No signal-dependent gain or AGC.
    struct Sensitivity {double p,d,pp,pd,dd,ppp,ppd,pdd;};
    static constexpr Sensitivity levels[cabinetCount-2]={
        {5.36,-.04,-3.54,.86,-.19,.80,-.40,-.04},
    };
    struct Coeff {
        double a,b,c,m0,m1,m2;
        void design(double rate,Shape shape,double hz,double q,double db) noexcept {
            double A=std::pow(10.,db/40.), k=1./q;
            double g=std::tan(3.14159265358979323846*hz/rate);
            if(shape==Bell){
                k/=A;
                m0=1.;m1=k*(A*A-1.);m2=0.;
            } else if(shape==Low){
                g/=std::sqrt(A);
                m0=1.;m1=k*(A-1.);m2=A*A-1.;
            } else {
                g*=std::sqrt(A);
                m0=A*A;m1=k*(1.-A)*A;m2=1.-A*A;
            }
            a=1./(1.+g*(g+k));b=g*a;c=g*b;
        }
        void blend(const Coeff& target,double t) noexcept {
            a+=(target.a-a)*t;b+=(target.b-b)*t;c+=(target.c-c)*t;
            m0+=(target.m0-m0)*t;m1+=(target.m1-m1)*t;m2+=(target.m2-m2)*t;
        }
    };
    struct Filter {
        double s1=0,s2=0;
        double tick(const Coeff& z,double input) noexcept {
            // Topology-preserving state-variable sections. Even at unity the
            // integrators stay warm, avoiding a cold start when leaving home.
            double v3=input-s2,v1=z.a*s1+z.b*v3,v2=s2+z.b*s1+z.c*v3;
            s1=2*v1-s1;s2=2*v2-s2;
            if(std::abs(s1)<1.e-25)s1=0;
            if(std::abs(s2)<1.e-25)s2=0;
            return z.m0*input+z.m1*v1+z.m2*v2;
        }
    };
    struct Transfer {
        std::array<Coeff,bands> eq{};
        std::array<double,taps> delay{},gain{};
        double trim=1.;
        void design(double rate,float radius,float distance,unsigned profile) noexcept {
            const auto& pattern=patterns[profile];
            const double r=radius*.01, d=distance*.01;
            const double r0=home[Radius]*.01,d0=home[Distance]*.01;
            // Relative angular aperture of a 26 cm active cone. Treble falls
            // fastest in the outer annulus. Pulling back averages more area.
            auto aperture=[](double t){return t*(.56+.44*t);};
            double p=(aperture(r)-aperture(r0))*std::pow((.036+d0)/(.036+d),.35);
            double far=std::log((d+.016)/(d0+.016));
            p*=pattern.aperture;
            eq[0].design(rate,Low,156,.71,-3.35*far*pattern.proximity);
            eq[1].design(rate,Bell,211,1.1,-.82*far*pattern.proximity+.3*p);
            eq[2].design(rate,Bell,(510+70*r)*pattern.focus,3.8,1.25*far+1.9*p);
            eq[3].design(rate,Bell,(1160+240*r)*pattern.focus,2.1,-4.0*p*pattern.mid+.6*far);
            eq[4].design(rate,High,1870*pattern.focus,.68,-11.8*p*pattern.beam+.65*far);
            eq[5].design(rate,Bell,(3890-980*r)*pattern.focus,4.1,2.4*far-2.0*p);
            eq[6].design(rate,High,4650*pattern.focus,.77,-9.6*p*pattern.treble-1.9*far);
            // Keep the first arrival synchronized. Only the differences in
            // path length change, preserving phase between acoustic sources.
            double lateral=.13*r;
            auto path=[&](double dx,double dy,double depth){
                double length=std::sqrt(dx*dx+dy*dy+(d+depth)*(d+depth));
                return rate*std::max(.00002,(length-d)/343.);
            };
            delay={path(lateral+.066,0,.013),path(pattern.width-lateral,0,.025),
                   path(lateral,pattern.height,.019),
                   path((profile==0?.32:pattern.width)-lateral,pattern.height,pattern.depth)};
            gain={-.135*p+.031*far,.103*far-.058*p,-.072*far-.043*p,
                  .077*far+.041*p};
            for(auto& a:gain)a*=pattern.scatter;
            // Static, input-independent sensitivity correction for the mic.
            // The rim loses less total energy once treble is already attenuated.
            double level=4.*p+.27*far-1.63*p*p+.46*p*far-.21*far*far;
            if(profile>=2){
                const auto& a=levels[profile-2];
                level=p*(a.p+p*(a.pp+a.ppp*p))+far*(a.d+a.dd*far+p*(a.pd+a.ppd*p+a.pdd*far));
            }
            trim=std::pow(10.,level/20.);
        }
        void blend(const Transfer& z,double t) noexcept {
            for(int i=0;i<bands;++i)eq[i].blend(z.eq[i],t);
            for(int i=0;i<taps;++i){
                delay[i]+=(z.delay[i]-delay[i])*t;
                gain[i]+=(z.gain[i]-gain[i])*t;
            }
            trim+=(z.trim-trim)*t;
        }
    } now{},desired{};
    static constexpr unsigned ring=512;
    struct Side {
        std::array<Filter,bands> filters{};
        std::array<float,ring> room{};
        unsigned write=0;
        float last=0;
        float tap(double samples) const noexcept {
            unsigned k=unsigned(samples);
            double fract=samples-k;
            float a=room[(write-k)&(ring-1)], b=room[(write-k-1)&(ring-1)];
            return float(a+fract*(b-a));
        }
    } side[2]{};
    double fs=48000;
    float lastRadius=-1,lastDistance=-1,reflectionLP=0;
    unsigned preset=0,lastProfile=cabinetCount;
    int frames=0,left=0;
public:
    void prepare(double rate,unsigned profile=0) noexcept {
        preset=profile<cabinetCount?profile:0;
        fs=rate;
        reflectionLP=float(1.-std::exp(-2.*3.14159265358979323846*3770./rate));
        frames=int(fs*.022);
        reset();
    }
    void reset() noexcept {
        for(auto& c:side)c=Side{};
        lastRadius=lastDistance=-1;
        left=0;
    }
    void aim(const Values& v) noexcept {aim(v,preset);}
    void aim(const Values& v,unsigned profile) noexcept {
        if(profile>=cabinetCount)profile=0;
        float r=params[Radius].checked(v[Radius]),d=params[Distance].checked(v[Distance]);
        if(r==lastRadius&&d==lastDistance&&profile==lastProfile)return;
        lastProfile=profile;
        desired.design(fs,r,d,profile);
        if(lastRadius<0)now=desired;
        else left=frames;
        lastRadius=r;lastDistance=d;
    }
    void advance() noexcept {
        if(left>1) {now.blend(desired,1./left);--left;}
        else if(left==1){now=desired;left=0;}
    }
    float tick(int channel,float sample) noexcept {
        auto& ch=side[channel];
        double y=sample;
        for(int i=0;i<bands;++i)y=ch.filters[i].tick(now.eq[i],y);
        ch.last+=reflectionLP*(float(y)-ch.last);
        if(std::abs(ch.last)<1.e-24f)ch.last=0.f;
        ch.room[ch.write]=ch.last;
        for(int i=0;i<taps;++i)y+=now.gain[i]*ch.tap(now.delay[i]);
        ch.write=(ch.write+1)&(ring-1);
        return float(y*now.trim);
    }
};
}
