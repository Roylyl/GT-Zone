// Shared by the Windows and macOS HID readers. Include in their anonymous
// namespace with DirectX math and the monotonic Clock type in scope.
struct Fusion {
    XMVECTOR rotation = XMQuaternionIdentity();
    XMVECTOR visible = XMQuaternionIdentity();
    XMVECTOR up = XMVectorZero(), bias = XMVectorZero(), sum = XMVectorZero();
    XMVECTOR quietSum = XMVectorZero();
    unsigned quietWindows{};
    XMVECTOR velocity = XMVectorZero(), slowVelocity = XMVectorZero();
    float weight{}, energy{}, quietTime{}, shortEnergy{};
    bool calibrated{}, haveUp{}, still{};
    Clock::time_point previous{}, baseline{};
    unsigned previousTick{}, baseTick{};
    double tickSeconds = 0.0001;
    mag::Heading heading;
    calibration::Wizard wizard;
    XMFLOAT3 previousMag{};
    float magAge{}, magWindow{}, correction{}, motionMemory{};
    unsigned changes{};
    bool usingBias{}, refining{};
    bool guarding{};
    GuardedBias guardedBias;
    XMFLOAT3 applied{};
    XMVECTOR previousRate=XMVectorZero();

    void field(const unsigned char* frame, ImuSample& s, float dt, float speed,
               const TrackingOptions& options) {
        // 0x99 0x65 payload. Tick occupies bytes 40..43, not magnetic Z.
        XMFLOAT3 raw{};
        std::memcpy(&raw.x,frame+32,4);
        std::memcpy(&raw.y,frame+36,4);
        std::memcpy(&raw.z,frame+52,4);
        if(!mag::detail::usable(raw))raw={};
        s.magRaw=raw;
        magWindow+=dt;
        magAge+=dt;
        if(mag::detail::usable(raw) && !mag::detail::same(raw,previousMag)){
            previousMag=raw;
            ++changes;
            magAge=0;
        }
        s.magFresh=mag::detail::usable(raw) && magAge<=.2f;
        if(magWindow>=1.f){
            s.magHz=changes/magWindow;
            magWindow=0;
            changes=0;
        }
        if(!s.magFresh)s.magHz=0;
        const auto r=heading.update(raw,rotation,up,dt,speed,options.field,options.magnetic && wizard.view().step==CalStep::Idle);
        if(r.correctionDeg!=0){
            auto yaw=XMQuaternionRotationNormal(up,XMConvertToRadians(r.correctionDeg));
            rotation=XMQuaternionNormalize(XMQuaternionMultiply(rotation,yaw));
            correction+=r.correctionDeg;
        }
        s.magState=r.status;
        s.magCorrection=correction;
        s.magError=r.errorDeg;
        s.magStrength=r.strength;
    }

    float interval(Clock::time_point now, unsigned tick) {
        if (previous == Clock::time_point{}) {
            previous = baseline = now;
            baseTick = previousTick = tick;
            return 0;
        }
        const double wall = std::chrono::duration<double>(now - previous).count();
        const double elapsed = std::chrono::duration<double>(now - baseline).count();
        const auto delta = tick - previousTick; // Unsigned subtraction handles timer wrap.
        previous = now;
        previousTick = tick;
        if (elapsed >= 0.25) {
            if (tick != baseTick) {
                const double scale = elapsed / (tick - baseTick);
                for (double unit : {0.001, 0.0001, 0.00001, 0.000001}) {
                    if (std::abs(scale - unit) < unit * 0.2) tickSeconds = unit;
                }
            }
            baseline = now;
            baseTick = tick;
        }
        double dt = delta * tickSeconds;
        if (dt < 0.0001 || dt > 0.03) dt = wall;
        return dt > 0 && dt <= 0.03 ? static_cast<float>(dt) : 0.f;
    }

    void learnBias(FXMVECTOR dps, float accel, float dt) {
        const auto residual = XMVectorSubtract(dps, bias);
        // A worn headset can vibrate even when the wearer is facing straight
        // ahead. Reject sustained turns using the window mean, and use its
        // variance to reject movement that averages to zero.
        if (dt > 0 && std::abs(accel - 9.81f) < 0.45f &&
            XMVectorGetX(XMVector3LengthSq(residual)) < 16.f) {
            sum = XMVectorAdd(sum, XMVectorScale(dps, dt));
            energy += XMVectorGetX(XMVector3LengthSq(dps)) * dt;
            weight += dt;
            // During initial acquisition, use full one-second windows: normal
            // worn tremor is noisier than a stationary desk measurement.
            if (weight < (calibrated ? 0.85f : refining ? 0.99995f : 0.7f)) return;
            auto mean = XMVectorScale(sum, 1.f / weight);
            const auto variance = energy / weight - XMVectorGetX(XMVector3LengthSq(mean));
            const auto offset = XMVectorGetX(XMVector3Length(XMVectorSubtract(mean, bias)));
            // A single worn-headset window can contain a small nod. Let
            // several quiet windows refine the estimate instead of rejecting
            // all future updates when one axis is initially off by 0.1 dps.
            const bool resting = variance < 0.07f;
            if(refining){
                // Initial acquisition accepts two adjacent worn-headset
                // windows with consistent bias along gravity. Later changes
                // require much tighter agreement so slow pans are preserved.
                const auto difference=XMVectorSubtract(mean,XMVectorScale(quietSum,1.f/std::max(1u,quietWindows)));
                const float delta=XMVectorGetX(XMVector3Length(difference));
                const auto bodyUp=XMVector3InverseRotate(up,rotation);
                const float vertical=std::abs(XMVectorGetX(XMVector3Dot(difference,bodyUp)));
                const bool acceptable=calibrated ? variance<=.06f && offset<=.055f :
                    variance<1.5f && offset<(resting?.72f:.45f) && (resting || still);
                const bool agree=calibrated?delta<.012f:delta<.24f && vertical<.08f;
                if(!acceptable || (quietWindows && !agree)){
                    quietWindows=0;
                    quietSum=XMVectorZero();
                }
                if(acceptable){
                    quietSum=XMVectorAdd(quietSum,mean);
                    if(++quietWindows==(calibrated?3u:2u)){
                        auto candidate=XMVectorScale(quietSum,1.f/quietWindows);
                        bias=calibrated?XMVectorLerp(bias,candidate,.7f):candidate;
                        calibrated=true;
                        quietWindows=0;
                        quietSum=XMVectorZero();
                    }
                }
            }else if (variance < 2.6f && (resting || still)) {
                if (!calibrated && offset < (resting ? 0.72f : 0.42f)) {
                    bias = mean;
                    calibrated = true;
                } else if (calibrated && variance < 1.3f && offset < 0.30f) {
                    quietSum = XMVectorAdd(quietSum, mean);
                    if (++quietWindows == 3) {
                        const auto candidate = XMVectorScale(quietSum, 1.f / 3.f);
                        if (XMVectorGetX(XMVector3Length(XMVectorSubtract(candidate, bias))) < 0.20f)
                            bias = XMVectorLerp(bias, candidate, .4f);
                        quietWindows = 0;
                        quietSum = XMVectorZero();
                    }
                }
            }
        }else if(refining){
            quietWindows=0;
            quietSum=XMVectorZero();
        }
        weight = energy = 0;
        sum = XMVectorZero();
    }

    XMVECTOR stabilize(FXMVECTOR rate, float dt, float strength, float predictionMs, ImuSample& state,const TrackingOptions& options) {
        auto ramp=[](float x,float a,float b){
            x=std::clamp((x-a)/(b-a),0.f,1.f);
            return x*x*(3.f-2.f*x);
        };
        state.hold=false;
        state.leadMs=0;
        state.predictionLeadMs=0;
        state.leadVelocity={};
        state.samplePeriodMs=dt*1000.f;
        const auto prior=previousRate;
        previousRate=rate;
        const float active = XMVectorGetX(XMVector3Length(rate));
        if (dt <= 0.f || dt > 0.015f) {
            velocity = slowVelocity = XMVectorZero();
            shortEnergy = quietTime = 0.f;
            still = false;
            visible = rotation;
            motionMemory=0;
        }
        velocity = XMVectorLerp(velocity, rate, dt / (dt + 0.003f));
        const float slowAlpha = dt / (dt + 0.045f);
        slowVelocity = XMVectorLerp(slowVelocity, rate, slowAlpha);
        shortEnergy += slowAlpha * (active * active - shortEnergy);
        const float slow = XMVectorGetX(XMVector3Length(slowVelocity));
        const float speed = XMVectorGetX(XMVector3Length(velocity));
        if (active > 5.5f || speed > 3.8f || slow > 2.1f || shortEnergy > 9.f) {
            still = false;
            quietTime = 0.f;
        } else if (!still) {
            quietTime = slow < 1.2f && shortEnergy < 4.f ? quietTime + dt : 0.f;
            still = quietTime >= 0.095f;
        }
        state.still = still;
        state.speedDps = speed;

        // Only the displayed pose is smoothed. There is no rate dead zone:
        // even sustained sub-degree turns keep advancing the underlying pose.
        const float ratio = speed / (still ? 3.5f : 4.5f);
        const float r2 = ratio * ratio;
        float tau = strength * (still ? 0.055f : 0.014f) / (1.f + r2 * r2);
        if(options.reading>0 || options.responsive){
            // Signed mean / RMS distinguishes a sustained fine pan from
            // oscillatory hand or pulse noise at the very same angular speed.
            const float coherence=slow/std::sqrt(shortEnergy+.0001f);
            const float intent=options.responsive ?
                ramp(coherence,.39f,.64f)*ramp(slow,.012f,.070f) :
                ramp(coherence,.32f,.79f)*ramp(slow,.012f,.060f);
            const float release=std::max({intent,ramp(active,2.6f,6.f),ramp(speed,1.85f,4.3f)});
            motionMemory=std::max(release,motionMemory*std::exp(-dt/.035f));
            const float read=1.f-motionMemory;
            const float scale=std::clamp(options.reading,1,4)*.25f;
            // Finite leak even at rest. Releasing the hold starts at the
            // displayed quaternion, never at a snapped anchor or fixed dead zone.
            auto delta=XMQuaternionMultiply(rotation,XMQuaternionConjugate(visible));
            const float error=XMConvertToDegrees(2.f*XMVectorGetX(XMVector3Length(delta)));
            const float follow=ramp(error,.025f+.025f*scale,.115f+.09f*scale);
            if(options.reading>0){
                tau=(.022f+.065f*scale)*read;
                if(!options.disableHold && still){
                    float hold=read*read*(1.f-follow);
                    tau+=(.035f+.29f*scale*scale)*hold;
                    state.hold=hold>.5f;
                }
                tau*=(1.f-follow);
            }else{
                // A quiet page benefits from more damping. As soon as the
                // motion becomes directional release it, even below 1 deg/s.
                tau=strength*(still?.105f:.012f)*read*read*(1.f-follow)/(1.f+r2*r2);
            }
        }
        if (tau <= 0.0001f || dt <= 0.f) visible = rotation;
        else visible = XMQuaternionNormalize(XMQuaternionSlerp(visible, rotation, dt / (tau + dt)));
        if (still || predictionMs <= 0.f || speed <= 3.f || dt <= 0.f || dt > 0.015f) return visible;

        // Project only velocity that the newest gyro report still supports.
        // A stop or direction reversal cancels the lead on that very report.
        const auto direction = XMVectorScale(velocity, 1.f / speed);
        const float sustained = std::clamp(XMVectorGetX(XMVector3Dot(rate, direction)), 0.f, speed);
        const float fade = std::clamp((sustained - 3.f) / 8.f, 0.f, 1.f);
        float lead = std::min(1.5f, predictionMs * 0.001f * sustained * fade);
        if(options.adaptivePrediction){
            // Attenuate extrapolation at braking and reversals. Do not
            // extrapolate across a missing report or against new motion.
            const float priorSpeed=XMVectorGetX(XMVector3Dot(prior,direction));
            const float projected=XMVectorGetX(XMVector3Dot(rate,direction));
            const float continuity=std::clamp(priorSpeed/(active+.0001f),0.f,1.f);
            const float brake=std::clamp((priorSpeed-projected)*.001f*predictionMs /
                (dt*(active+1.f)),0.f,1.f);
            lead*=ramp(continuity,0.f,.75f)*(1.f-.85f*brake)*ramp(sustained,3.f,9.f);
            if(lead>0.f && lead<1.35f && continuity>.9f && brake<.15f && projected>active*.96f){
                state.leadVelocity={-XMVectorGetX(velocity),-XMVectorGetY(velocity),XMVectorGetZ(velocity)};
                state.predictionLeadMs=1000.f*lead/speed;
            }
        }
        state.leadMs=1000.f*lead/speed;
        const auto delta = XMQuaternionRotationNormal(direction, XMConvertToRadians(lead));
        return XMQuaternionNormalize(XMQuaternionMultiply(delta, visible));
    }

    bool update(const unsigned char* frame, Clock::time_point now, ImuSample& state,
                int predictionMs, int stabilityPercent, const TrackingOptions& options={}) {
        float raw[6];
        unsigned tick;
        std::memcpy(raw, frame + 4, sizeof(raw));
        std::memcpy(&tick, frame + 40, sizeof(tick));
        for (float v : raw) if (!std::isfinite(v) || std::abs(v) > 4096) return false;
        const auto accel = XMVectorSet(raw[0], raw[1], raw[2], 0);
        const float length = XMVectorGetX(XMVector3Length(accel));
        if (length < 0.1f || length > 160) return false;
        auto dps = XMVectorSet(raw[3], raw[4], raw[5], 0);
        const float dt = interval(now, tick);
        if(usingBias!=options.savedBias || (usingBias && !mag::detail::same(applied,options.gyroBias))){
            usingBias=options.savedBias;
            applied=options.gyroBias;
            calibrated=usingBias;
            bias=usingBias?XMLoadFloat3(&applied):XMVectorZero();
            guardedBias.reset(true);
            weight=energy=0; sum=XMVectorZero();
            quietWindows=0; quietSum=XMVectorZero();
        }
        if(guarding!=options.guardBias || refining!=options.refineBias || (refining && (dt<=0 || dt>.015f))){
            guarding=options.guardBias;
            guardedBias.reset(true);
            refining=options.refineBias;
            weight=energy=0; sum=XMVectorZero();
            quietWindows=0; quietSum=XMVectorZero();
        }
        if(!usingBias || refining){
            if(guarding)guardedBias.observe(dps,accel,length,dt,up,bias,calibrated);
            else learnBias(dps,length,dt);
        }
        XMStoreFloat3(&state.bias,bias);
        state.mounted=options.savedMount;
        state.mount=options.mount;
        const auto rate = XMVectorSubtract(dps, bias);
        auto omega = XMVectorScale(rate, XM_PI / 180.f);

        // Learn the gravity direction in the initial head frame. A cross
        // product corrects tilt drift without imposing any magnetic heading.
        if (std::abs(length - 9.81f) < 0.45f) {
            const auto measured = XMVectorScale(accel, 1.f / length);
            if (!haveUp) {
                up = XMVector3Rotate(measured, rotation);
                haveUp = true;
            }
            const auto estimated = XMVector3InverseRotate(up, rotation);
            if (XMVectorGetX(XMVector3Dot(measured, estimated)) > 0.96f) {
                const auto error = XMVector3Cross(measured, estimated);
                // Acceleration in a fast turn also includes the motion of the
                // glasses around the neck. Give gravity less weight then.
                const float speed2 = XMVectorGetX(XMVector3LengthSq(rate));
                omega = XMVectorAdd(omega, XMVectorScale(error, 0.65f / (1.f + speed2 / 625.f)));
            }
        }
        const auto increment = XMQuaternionNormalize(XMVectorSetW(XMVectorScale(omega, 0.5f * dt), 1));
        rotation = XMQuaternionNormalize(XMQuaternionMultiply(increment, rotation));
        field(frame,state,dt,XMVectorGetX(XMVector3Length(rate)),options);
        wizard.add(dps,accel,rotation,state.magRaw,dt);
        state.calibration=wizard.view();
        const auto output = stabilize(rate, dt, stabilityPercent * 0.01f, static_cast<float>(predictionMs), state,options);
        // Reflect the sensor's right-handed frame across Z for DirectX's
        // forward +Z camera. The vector part of a quaternion is an axial vector.
        state.x = -XMVectorGetX(output);
        state.y = -XMVectorGetY(output);
        state.z = XMVectorGetZ(output);
        state.w = XMVectorGetW(output);
        state.measured = {-XMVectorGetX(rotation), -XMVectorGetY(rotation),
                           XMVectorGetZ(rotation), XMVectorGetW(rotation)};
        // Unlike angular velocity, acceleration is a polar vector.
        state.worldUp = {XMVectorGetX(up), XMVectorGetY(up), -XMVectorGetZ(up)};
        state.biasCalibrated = calibrated;
        return true;
    }
};
