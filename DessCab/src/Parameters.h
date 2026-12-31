#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace dc {
// Plain IDs are stable in AU and in saved state. The original two VST3
// automation endpoints (0 = Three, 1 = Basalt) must also stay stable.
inline constexpr unsigned cabinetCount=3;
inline constexpr const char* names[cabinetCount]={"Three 412","BASALT","Grove 412"};
inline constexpr unsigned vstOrder[cabinetCount]={0,2,1};
// Call only for an already verified built-in IR. External WAVs may have
// identical names or already include a non-neutral mic position.
inline constexpr unsigned profileForFile(std::string_view path) noexcept {
    auto separator=path.find_last_of("/\\");
    if(separator!=std::string_view::npos)path.remove_prefix(separator+1);
    if(path.size()>=4&&path.substr(path.size()-4)==".wav")path.remove_suffix(4);
    for(unsigned i=1;i<cabinetCount;++i)if(path==names[i])return i;
    return 0; // original mic, also the fallback for older bundled cabinets
}
// Never renumber these. The AU exposes bypass through its native property.
enum Param : unsigned { Radius, Distance, Voice, Trim, Bypass, Count };
struct Parameter {
    const char* name;
    const char* unit;
    float min, max, initial;
    bool step;
    float checked(float v) const noexcept {
        if (!std::isfinite(v)) return initial;
        v = std::clamp(v, min, max);
        if(std::abs(v-initial)<1.e-5f)return initial;
        return step ? std::round(v) : v;
    }
    double normalized(float v) const noexcept {
        v=checked(v);
        if(step&&max>1){
            for(unsigned i=0;i<cabinetCount;++i)if(v==vstOrder[i])return double(i)/(cabinetCount-1);
        }
        return (v-double(min))/(double(max)-min);
    }
    float plain(double v) const noexcept {
        const auto raw=checked(float(min + v*(double(max)-min)));
        return step&&max>1?float(vstOrder[unsigned(raw)]):raw;
    }
};
inline constexpr std::array<Parameter,Count> params{{
    {"Cap to edge", "%", 0, 100, 35, false},
    {"Distance", "cm", 1, 20, 5.1f, false},
    {"Cabinet", "", 0, cabinetCount-1, 0, true},
    {"Output", "dB", -18, 12, 0, false},
    {"Bypass", "", 0, 1, 0, true}
}};
using Values = std::array<float,Count>;
inline constexpr Values home = []{
    Values v{};
    for (unsigned i=0;i<Count;++i) v[i]=params[i].initial;
    return v;
}();
inline bool supports(double fs) noexcept {return fs>=32000 && fs<=192000;}
inline constexpr double tailTime = .12;
}
