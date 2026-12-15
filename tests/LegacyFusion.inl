// Frozen GT-Zone 1.0.0 reference from src/Imu.cpp. Only the type was renamed.
// Keep separate: even the 1.1 fallback now decodes magnetic telemetry.
struct LegacyFusion {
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
            if (weight < (calibrated ? 0.85f : 0.7f)) return;
            auto mean = XMVectorScale(sum, 1.f / weight);
            const auto variance = energy / weight - XMVectorGetX(XMVector3LengthSq(mean));
            const auto offset = XMVectorGetX(XMVector3Length(XMVectorSubtract(mean, bias)));
            // A single worn-headset window can contain a small nod. Let
            // several quiet windows refine the estimate instead of rejecting
            // all future updates when one axis is initially off by 0.1 dps.
            const bool resting = variance < 0.07f;
            if (variance < 2.6f && (resting || still)) {
                if (!calibrated && offset < (resting ? 0.72f : 0.42f)) {
                    bias = mean;
                    calibrated = true;
                } else if (calibrated && variance < 1.3f && offset < 0.30f) {
                    quietSum = XMVectorAdd(quietSum, mean);
                    if (++quietWindows == 3) {
                        const auto candidate = XMVectorScale(quietSum, 1.f / 3.f);
                        if (XMVectorGetX(XMVector3Length(XMVectorSubtract(candidate, bias))) < 0.20f)
                            bias = XMVectorLerp(bias, candidate, 0.4f);
                        quietWindows = 0;
                        quietSum = XMVectorZero();
                    }
                }
            }
        }
        weight = energy = 0;
        sum = XMVectorZero();
    }

    XMVECTOR stabilize(FXMVECTOR rate, float dt, float strength, float predictionMs, ImuSample& state) {
        const float active = XMVectorGetX(XMVector3Length(rate));
        if (dt <= 0.f || dt > 0.015f) {
            velocity = slowVelocity = XMVectorZero();
            shortEnergy = quietTime = 0.f;
            still = false;
            visible = rotation;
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
        const float tau = strength * (still ? 0.055f : 0.014f) / (1.f + r2 * r2);
        if (tau <= 0.0001f || dt <= 0.f) visible = rotation;
        else visible = XMQuaternionNormalize(XMQuaternionSlerp(visible, rotation, dt / (tau + dt)));
        if (still || predictionMs <= 0.f || speed <= 3.f || dt <= 0.f || dt > 0.015f) return visible;

        // Project only velocity that the newest gyro report still supports.
        // A stop or direction reversal cancels the lead on that very report.
        const auto direction = XMVectorScale(velocity, 1.f / speed);
        const float sustained = std::clamp(XMVectorGetX(XMVector3Dot(rate, direction)), 0.f, speed);
        const float fade = std::clamp((sustained - 3.f) / 8.f, 0.f, 1.f);
        const float lead = std::min(1.5f, predictionMs * 0.001f * sustained * fade);
        const auto delta = XMQuaternionRotationNormal(direction, XMConvertToRadians(lead));
        return XMQuaternionNormalize(XMQuaternionMultiply(delta, visible));
    }

    bool update(const unsigned char* frame, Clock::time_point now, ImuSample& state,
                int predictionMs, int stabilityPercent) {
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
        learnBias(dps, length, dt);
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
        const auto output = stabilize(rate, dt, stabilityPercent * 0.01f, static_cast<float>(predictionMs), state);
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
