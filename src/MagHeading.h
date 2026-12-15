#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// All orientations here are in the sensor's right-handed frame, before the
// renderer's Z reflection. Magnetic corrections are about measured gravity only.
namespace mag {
using DirectX::XMFLOAT3;
using DirectX::FXMVECTOR;

namespace detail {
inline bool usable(XMFLOAT3 a) {
    const float n = a.x*a.x + a.y*a.y + a.z*a.z;
    return n > 1.e-10f && n < 1.e10f;
}
inline bool same(XMFLOAT3 a, XMFLOAT3 b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// Small double precision normal equations, only used on finishing a calibration.
using V = std::array<double,3>;
using M = std::array<V,3>; // rows
inline V scaled(V a,double k) { return {k*a[0],k*a[1],k*a[2]}; }
inline V plus(V a,V b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
inline V minus(V a,V b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
inline double dot(V a,V b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
inline V mul(const M& a,V b) { return {dot(a[0],b),dot(a[1],b),dot(a[2],b)}; }
inline V cross(V a,V b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline double det(const M& a) { return dot(cross(a[0],a[1]),a[2]); }
inline M inverse(const M& a) {
    M out{};
    const double d=det(a);
    for(int k=0;k<3;++k) {
        const V v=scaled(cross(a[(k+1)%3],a[(k+2)%3]),1/d);
        for(int j=0;j<3;++j) out[j][k]=v[j];
    }
    return out;
}

// The first eigenvalue is the boundary where E - t*I ceases to be positive
// definite. At the boundary two independent rows give its null direction.
inline bool fieldAxis(M e,V& axis,double& rms,double& separation) {
    double lo=0,hi=std::min({e[0][0],e[1][1],e[2][2]});
    for(int i=0;i<34;++i) {
        const double t=(lo+hi)*.5;
        M a=e;
        for(int k=0;k<3;++k) a[k][k]-=t;
        if(a[0][0]>0 && a[0][0]*a[1][1]>a[0][1]*a[0][1] && det(a)>0) lo=t;
        else hi=t;
    }
    rms=std::sqrt(hi);
    for(int k=0;k<3;++k) e[k][k]-=hi;
    double norm2=0;
    for(int k=0;k<3;++k) {
        const V v=cross(e[k],e[(k+1)%3]);
        if(dot(v,v)>norm2) { norm2=dot(v,v); axis=v; }
    }
    if(!(norm2>1.e-14)) return false;
    axis=scaled(axis,1/std::sqrt(norm2));
    separation=std::sqrt(norm2)/(e[0][0]+e[1][1]+e[2][2]);
    return separation>.004 && separation>4*hi && rms<.048;
}
} // namespace detail

struct Calibration {
    // Field in gyro axes, relative to the local calibration strength:
    // body = matrix * (raw - offset). No magnetic north is persisted.
    float matrix[9]{},offset[3]{},quality{};

    bool valid() const {
        if(!(quality>=.5f && quality<=1.f)) return false;
        double sum=0;
        for(auto x:matrix) sum+=double(x)*x;
        const double scale=std::sqrt(sum/3);
        if(!(scale>1.e-5 && scale<1.e4)) return false;
        for(auto x:offset) if(!(std::abs(x)*scale<5)) return false;
        const auto m=matrix;
        const double d=m[0]*(m[4]*m[8]-m[5]*m[7])+m[1]*(m[5]*m[6]-m[3]*m[8])+m[2]*(m[3]*m[7]-m[4]*m[6]);
        return std::abs(d)>.65*scale*scale*scale;
    }
    DirectX::XMVECTOR body(XMFLOAT3 raw) const {
        const float x=raw.x-offset[0], y=raw.y-offset[1], z=raw.z-offset[2];
        const auto f=[&](int i){ return matrix[i]*x+matrix[i+1]*y+matrix[i+2]*z; };
        return DirectX::XMVectorSet(f(0),f(3),f(6),0);
    }
};

struct FitReport {
    float spread{}, residual{}, separation{};
    unsigned readings{};
    XMFLOAT3 reference{};  // Diagnostic only, valid in the training frame.
};

class Calibrator {
    struct Row {
        XMFLOAT3 raw;
        DirectX::XMFLOAT4 q;
        detail::V field() const { return {raw.x,raw.y,raw.z}; }
        detail::M attitude() const {
            using namespace DirectX;
            XMFLOAT3X3 a;
            XMStoreFloat3x3(&a,XMMatrixRotationQuaternion(XMLoadFloat4(&q)));
            detail::M r;
            for(int i=0;i<3;++i) for(int j=0;j<3;++j) r[i][j]=a.m[i][j];
            return r;
        }
    };
    std::vector<Row> rows;
    float elapsed{},age{};
    XMFLOAT3 last{};
public:
    void reset() { rows.clear(); elapsed=age=0; last={}; }
    void add(XMFLOAT3 raw,FXMVECTOR rotation,float dt) {
        using namespace DirectX;
        if(!(dt>=0.f && dt<=.04f)) { reset(); return; }
        age+=dt;
        if(age>.25f) reset();
        if(age<.007f || !detail::usable(raw) || detail::same(raw,last) ||
           !(std::abs(XMVectorGetX(XMVector4LengthSq(rotation))-1)<.005f)) return;
        if(rows.size()>=8000) return;
        Row r{raw,{}};
        XMStoreFloat4(&r.q,rotation);
        rows.push_back(r);
        last=raw;
        elapsed+=std::min(age,.04f);
        age=0;
    }
    float progress() const { return std::min(elapsed/6.f,1.f); }

    Calibration finish(FitReport* report=nullptr) const {
        using namespace detail;
        if(report) *report={0,0,0,unsigned(rows.size())};
        if(progress()<1.f || rows.size()<150) return {};
        // For an unknown unit world field h, R_i*h is its prediction in the
        // package axes (DirectX uses row vectors for the forward transform).
        // Regress each entry of R on centered raw data. The direction h that
        // minimizes || (R - fitted_R)*h ||² simultaneously determines the
        // sensor-to-gyro map, cross-axis scale and hard-iron correction.
        const double w=1./rows.size();
        V center{};
        M mean{};
        for(const auto& r:rows) {
            center=plus(center,scaled(r.field(),w));
            auto a=r.attitude();
            for(int k=0;k<3;++k) mean[k]=plus(mean[k],scaled(a[k],w));
        }
        M gram{},fit[3]{};
        for(const auto& r:rows) {
            const V x=minus(r.field(),center);
            auto a=r.attitude();
            for(int k=0;k<3;++k) {
                gram[k]=plus(gram[k],scaled(x,w*x[k]));
                for(int j=0;j<3;++j)
                    fit[k][j]=plus(fit[k][j],scaled(x,w*(a[k][j]-mean[k][j])));
            }
        }
        const double energy=gram[0][0]+gram[1][1]+gram[2][2];
        if(report && energy>0) report->spread=float(det(gram)/(energy*energy*energy));
        if(!(energy>1.e-10 && det(gram)>.0001*energy*energy*energy)) return {};
        const auto inv=inverse(gram);
        for(auto& k:fit) for(auto& c:k) c=mul(inv,c);
        M e{};
        for(const auto& r:rows) {
            auto a=r.attitude();
            const auto x=minus(r.field(),center);
            for(int k=0;k<3;++k) {
                const V v=minus(minus(a[k],mean[k]),mul(fit[k],x));
                for(int j=0;j<3;++j) e[j]=plus(e[j],scaled(v,w*v[j]));
            }
        }
        V h{};
        double residual=0,coverage=0;
        const bool unique=fieldAxis(e,h,residual,coverage);
        if(report) {
            report->residual=float(residual);
            report->separation=float(coverage);
        }
        if(!unique) return {};
        M map{};
        for(int k=0;k<3;++k) for(int j=0;j<3;++j)
            map[k]=plus(map[k],scaled(fit[k][j],h[j]));
        const double d=det(map);
        if(!(std::cbrt(std::abs(d))*std::sqrt(energy)>.23)) return {};
        const auto zero=minus(center,mul(inverse(map),mul(mean,h)));
        if(report) {
            const float sign=d<0?-1.f:1.f;
            report->reference={sign*float(h[0]),sign*float(h[1]),sign*float(h[2])};
        }
        Calibration out{};
        for(int k=0;k<3;++k) {
            out.offset[k]=float(zero[k]);
            // The sign of h is arbitrary. Pick the right-handed solution.
            for(int j=0;j<3;++j) out.matrix[3*k+j]=float(d<0?-map[k][j]:map[k][j]);
        }
        out.quality=float(.5+.5*std::min(1.-residual/.048,std::min(coverage/.04,1.)));
        return out.valid()?out:Calibration{};
    }
};

enum class Status { Off, Unavailable, Uncalibrated, Acquiring, Tracking, Disturbed };
struct Result {
    Status status{Status::Off};
    float correctionDeg{}, errorDeg{}, strength{};
};

class Heading {
    static constexpr float relockDeg=1.15f;
    XMFLOAT3 last{},sum{},reference{},firstHalf{};
    Result result{};
    unsigned count{},halfCount{};
    float age{},clean{},meanStrength{},refDip{},error{},integral{},rate{},watch{};
    bool locked{},suspended{};

    Result hold(Status s) {
        result.status=s;
        result.correctionDeg=0;
        rate=clean=watch=0;
        if(locked && s==Status::Disturbed) suspended=true;
        if(!locked) { count=halfCount=0; sum={}; meanStrength=0; }
        return result;
    }
public:
    void reset() { *this=Heading{}; }
    // Called at gyro cadence. Only independent magnetic reports update the
    // observer. The bounded correction is spread over gyro frames.
    Result update(XMFLOAT3 raw,FXMVECTOR rotation,FXMVECTOR up,float dt,float speedDps,
                  const Calibration& cal,bool enabled) {
        using namespace DirectX;
        if(!enabled) {
            if(result.status!=Status::Off) reset();
            return {};
        }
        if(!cal.valid()) { reset(); return hold(Status::Uncalibrated); }
        if(!(dt>0 && dt<=.04f) || !std::isfinite(speedDps) ||
           !(std::abs(XMVectorGetX(XMVector4LengthSq(rotation))-1)<.005f) ||
           !(std::abs(XMVectorGetX(XMVector3LengthSq(up))-1)<.005f)) {
            reset();
            return hold(Status::Unavailable);
        }
        age+=dt;
        if(!detail::usable(raw) || (detail::same(raw,last) && age>.20f)) {
            result.strength=0;
            return hold(Status::Unavailable);
        }
        if(speedDps>55.f) return hold(Status::Acquiring);
        if(detail::same(raw,last)) {
            result.correctionDeg=age<.06f ? dt*rate : 0.f;
            return result;
        }
        last=raw;
        const float step=std::min(age,.05f);
        age=0;
        auto world=XMVector3Rotate(cal.body(raw),rotation);
        result.strength=XMVectorGetX(XMVector3Length(world));
        if(!(std::abs(result.strength-1.f)<.095f))
            return hold(Status::Disturbed);

        world=XMVectorScale(world,1/result.strength);
        const auto vertical=[&](FXMVECTOR f){ return XMVectorGetX(XMVector3Dot(f,up)); };
        const auto horizontal=[&](FXMVECTOR f){
            return XMVector3Normalize(XMVectorSubtract(f,XMVectorScale(up,vertical(f))));
        };
        // A near-vertical field gives an ill-conditioned bearing.
        if(std::abs(vertical(world))>.96f) return hold(Status::Disturbed);
        if(!locked) {
            auto accum=XMLoadFloat3(&sum);
            if(count && XMVectorGetX(XMVector3Dot(world,XMVector3Normalize(accum)))<.997f)
                return hold(Status::Disturbed);
            accum=XMVectorAdd(accum,world);
            XMStoreFloat3(&sum,accum);
            meanStrength+=(result.strength-meanStrength)/float(++count);
            clean+=step;
            result.status=Status::Acquiring;
            if(!halfCount && clean>=.625f) {
                halfCount=count;
                firstHalf=sum;
            }
            if(count>=24 && clean>=1.25f) {
                // A moving field during acquisition can give a plausible
                // average that is inconsistent with either end of the window.
                // Apply the same tolerance as a relock before fixing the anchor.
                const auto first=XMLoadFloat3(&firstHalf);
                const auto a=XMVector3Normalize(first);
                const auto b=XMVector3Normalize(XMVectorSubtract(accum,first));
                const float limit=std::cos(XMConvertToRadians(relockDeg));
                if(halfCount<12 || count-halfCount<12 ||
                   XMVectorGetX(XMVector3Dot(a,b))<limit ||
                   XMVectorGetX(XMVector3Dot(horizontal(a),horizontal(b)))<limit)
                    return hold(Status::Acquiring);
                const auto mean=XMVector3Normalize(accum);
                XMStoreFloat3(&reference,horizontal(mean));
                refDip=std::asin(std::clamp(vertical(mean),-1.f,1.f));
                locked=true;
            }
            return result;
        }
        const auto bearing=horizontal(world),target=XMLoadFloat3(&reference);
        const float innovation=XMConvertToDegrees(std::atan2(vertical(XMVector3Cross(bearing,target)),
                                                         XMVectorGetX(XMVector3Dot(bearing,target))));
        const float gap=innovation-error;
        // A nearby magnet can change azimuth without a measurable change in
        // strength or dip. Compare it to the gyro-propagated world direction.
        // Keep the good reference frozen during a disturbance, even a long one.
        if(std::abs(result.strength-meanStrength)>.06f ||
           std::abs(std::asin(vertical(world))-refDip)>.065f ||
           std::abs(innovation)>9.f || std::abs(gap)>(suspended?relockDeg:3.8f))
            return hold(Status::Disturbed);
        watch+=step/(.075f+step)*(gap-watch);
        if(std::abs(watch)>1.2f) return hold(Status::Disturbed);
        // Wait for evidence on the first ambiguous sample. Feeding even a
        // fraction of it to the observer could mask a persistent field step.
        if(std::abs(gap)>1.3f) {
            rate=result.correctionDeg=0;
            return result;
        }
        clean+=step;
        if(!suspended) error+=step/(.42f+step)*gap;
        result.errorDeg=error;
        if(clean<.55f) {
            result.status=Status::Acquiring;
            result.correctionDeg=0;
            return result;
        }
        suspended=false;
        const float confidence=std::min(1.f,(clean-.55f)*2.f);
        // Integral is a separate yaw drift estimate. It never modifies the
        // user's gyro bias or accelerometer solution and cannot wind up.
        integral=std::clamp(integral+.003f*step*confidence*error,-.12f,.12f);
        rate=confidence*std::clamp(.14f*error+integral,-.30f,.30f);
        result.status=Status::Tracking;
        result.correctionDeg=dt*rate;
        return result;
    }
};
} // namespace mag
