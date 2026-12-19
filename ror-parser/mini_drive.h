/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2026 Petr Ohlidal & Rigs of Rods Contributors
    Copyright 2025-2026 RoR Android Contributors
    Modified / ported for Android (C++17 / OpenGL ES 2.0 / NDK), 2025-2026.

    RoR Android is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    RoR Android is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with RoR Android. If not, see <https://www.gnu.org/licenses/>.
*/

// mini_drive.h
//
// Двигатель, сцепление и автоматическая коробка передач: порт класса Engine
// из Rigs of Roads (source/main/gameplay/Engine.cpp), без звука, наддува и сети.
// Не зависит ни от OGRE, ни от парсера.
//
// Единицы как в RoR: обороты в об/мин, момент в Н·м, «обороты колёс» в об/мин.
//
// Лицензия: GPLv3 (алгоритмы повторяют исходники Rigs of Rods).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace mini {

// ----------------------------------------------------------- описание из файла
struct EngineDef
{
    bool present = false;
    float min_rpm = 1000, max_rpm = 6000;   // shift_down_rpm / shift_up_rpm из секции engine
    float torque = 0;                       // максимальный момент, Н·м
    float diff_ratio = 1;                   // global_gear_ratio
    float reverse_ratio = 1, neutral_ratio = 0;
    std::vector<float> gears;               // передачи вперёд (без главной пары)
    // engoption (-1 = не задано, берётся значение по умолчанию)
    float inertia = 10.0f;
    char type = 't';                        // c = легковой, t = грузовой, e = электро
    float clutch_force = -1, shift_time = -1, clutch_time = -1, post_shift_time = -1;
    float idle_rpm = -1, stall_rpm = -1, max_idle_mixture = -1, min_idle_mixture = -1, braking_torque = -1;
    // кривая момента: (обороты, доля от максимального момента), по возрастанию оборотов
    std::vector<std::pair<float, float>> curve;
    // engturbo
    bool has_turbo = false;
    int turbo_ver = 1, num_turbos = 1;
    float turbo_inertia = 1.0f;
    float t_p1 = 0, t_p2 = 0, t_p3 = 0, t_p4 = 0, t_p5 = 0, t_p6 = 0, t_p7 = 0, t_p8 = 0, t_p9 = 0, t_p10 = 0, t_p11 = 0;
};

// Готовые кривые из resources/config/torque_models.cfg Rigs of Rods
inline bool PredefinedTorqueCurve(const std::string& name, std::vector<std::pair<float, float>>& out)
{
    struct M { const char* n; std::vector<std::pair<float, float>> c; };
    static const std::vector<M> models = {
        {"default", {{0, 1.0f}, {1000, 1.0f}, {10000, 1.0f}}},
        {"diesel", {{0, 0}, {1000, 0.79f}, {1500, 0.9f}, {2000, 0.97f}, {2500, 0.99f}, {3000, 0.9f}, {3500, 0.77f}}},
        {"turbodiesel", {{0, 0}, {1000, 0.89f}, {1500, 1}, {2000, 1}, {2500, 1}, {3000, 1}, {3500, 1}, {4000, 0.89f}, {4500, 0.81f}, {5000, 0.65f}}},
        {"gas", {{0, 0}, {1000, 0.75f}, {1500, 0.8f}, {2000, 0.88f}, {2500, 0.93f}, {3000, 1.0f}, {3500, 0.98f}, {4000, 0.93f}, {4500, 0.9f}, {5000, 0.88f}, {5500, 0.83f}, {6000, 0.78f}}},
        {"turbogas", {{0, 0}, {1000, 0.67f}, {1500, 1}, {2000, 1}, {2500, 1}, {3000, 1}, {3500, 1}, {4000, 1}, {4500, 1}, {5000, 0.95f}, {5500, 0.88f}, {6000, 0.83f}}},
        {"wheelloader", {{0, 0}, {800, 0.66f}, {900, 0.74f}, {1000, 0.81f}, {1100, 0.88f}, {1200, 0.96f}, {1300, 0.99f}, {1400, 1.0f}, {1500, 0.93f}, {1600, 0.88f}, {1700, 0.85f}, {1800, 0.77f}, {1900, 0.74f}, {2000, 0.7f}, {2100, 0.66f}, {2200, 0.63f}, {2300, 0.59f}}},
        {"compacttractor", {{1800, 0.87f}, {2000, 0.87f}, {2200, 0.84f}, {2400, 0.85f}, {2600, 0.88f}, {2800, 0.88f}, {3000, 0.89f}, {3200, 0.93f}, {3400, 0.96f}, {3600, 1.0f}}},
        {"tractor", {{1000, 0.9f}, {1100, 0.93f}, {1200, 0.98f}, {1300, 0.99f}, {1400, 1.0f}, {1500, 1.0f}, {1600, 0.97f}, {1700, 0.93f}, {1800, 0.87f}, {1900, 0.83f}, {2000, 0.77f}, {2100, 0.67f}, {2200, 0.5f}}},
        {"hydrostatic", {{400, 1.0f}, {600, 0.7f}, {800, 0.55f}, {1000, 0.4f}, {1200, 0.35f}, {1400, 0.3f}, {1600, 0.25f}}},
    };
    for (const M& m : models) if (name == m.n) { out = m.c; return true; }
    return false;
}

// Дифференциал (порт Differentials.cpp)
enum DiffKind { DIFF_SPLIT = 0, DIFF_OPEN, DIFF_VISCOUS, DIFF_LOCKED };

struct DiffDef
{
    int a = 0, b = 0;                 // колёса (для межколёсного) или индексы межколёсных (для межосевого)
    std::vector<char> kinds;          // s o v l; первый активен
};

struct DiffData { float speed[2]; float delta_rotation; float out_torque[2]; float in_torque; float dt; };

inline void CalcDiff(char kind, DiffData& d)
{
    switch (kind)
    {
    case 's': d.out_torque[0] = d.out_torque[1] = d.in_torque / 2.0f; break;
    case 'o':
    {
        d.out_torque[0] = d.out_torque[1] = d.in_torque;
        float sum = std::fabs(d.speed[0]) + std::fabs(d.speed[1]);
        float mn = std::fmin(std::fabs(d.speed[0]), std::fabs(d.speed[1]));
        float ratio = mn > 1.0f ? std::fabs(d.speed[0]) / sum : 0.5f;
        d.out_torque[0] *= std::fmin(std::fmax(ratio, 0.1f), 0.9f);
        d.out_torque[1] *= std::fmin(std::fmax(1.0f - ratio, 0.1f), 0.9f);
        break;
    }
    case 'v':
    {
        const float damp = 10000.0f;
        float ds = d.speed[0] - d.speed[1];
        d.out_torque[0] = d.out_torque[1] = d.in_torque / 2.0f;
        d.out_torque[0] -= ds * damp; d.out_torque[1] += ds * damp;
        break;
    }
    case 'l':
    default:
    {
        const float rate = 1000000.0f, damp = rate / 100.0f;
        float ds = d.speed[0] - d.speed[1];
        d.out_torque[0] = d.out_torque[1] = d.in_torque / 2.0f;
        d.delta_rotation += ds * d.dt;
        d.out_torque[0] -= d.delta_rotation * rate; d.out_torque[0] -= ds * damp;
        d.out_torque[1] += d.delta_rotation * rate; d.out_torque[1] += ds * damp;
        break;
    }
    }
}

// ----------------------------------------------------------- двигатель
class DriveEngine
{
public:
    enum AutoSelect { REAR, NEUTRAL, DRIVE, TWO, ONE, MANUALMODE };
    enum GearboxMode { GB_AUTO = 0, GB_SEMI_AUTO = 1, GB_MANUAL = 2 };

    void init(const EngineDef& d, bool start_running = true)
    {
        // как в конструкторе Engine::Engine
        engine_torque_ = d.torque;
        diff_ratio_ = d.diff_ratio;
        min_rpm_ = std::fabs(d.min_rpm); max_rpm_ = std::fabs(d.max_rpm);
        braking_torque_ = -d.torque / 5.0f;
        idle_rpm_ = std::min(min_rpm_, 800.0f);
        num_gears_ = (int)d.gears.size();
        gear_ratios_.clear();
        gear_ratios_.push_back(-d.reverse_ratio * diff_ratio_);
        gear_ratios_.push_back(d.neutral_ratio * diff_ratio_);
        for (float g : d.gears) gear_ratios_.push_back(g * diff_ratio_);
        if (num_gears_ == 0) gear_ratios_.push_back(diff_ratio_);
        curve_ = d.curve;
        if (curve_.empty()) PredefinedTorqueCurve("default", curve_);
        full_range_ = max_rpm_ - min_rpm_; third_range_ = full_range_ / 3.0f; half_range_ = full_range_ / 2.0f;

        // как SetEngineOptions
        inertia_ = d.inertia; type_ = d.type; clutch_force_ = d.clutch_force;
        // Совпадаем с RoR вместе с его особенностью: ActorSpawner::ProcessEngoption передаёт shift_time
        // в параметр ctime, а clutch_time в stime функции SetEngineOptions, то есть значения меняются местами.
        if (d.shift_time > 0) clutch_time_ = d.shift_time;
        if (d.clutch_time > 0) shift_time_ = d.clutch_time;
        if (d.post_shift_time > 0) post_shift_time_ = d.post_shift_time;
        if (d.idle_rpm > 0) idle_rpm_ = d.idle_rpm;
        if (d.stall_rpm > 0) stall_rpm_ = d.stall_rpm;
        if (d.max_idle_mixture > 0) max_idle_mixture_ = d.max_idle_mixture;
        if (d.min_idle_mixture > 0) min_idle_mixture_ = d.min_idle_mixture;
        if (d.braking_torque > 0) braking_torque_ = -d.braking_torque;
        shift_time_ = std::max(0.0f, shift_time_);
        post_shift_time_ = std::max(0.0f, post_shift_time_);
        shift_time_ = std::max(1e-4f, shift_time_);
        post_shift_time_ = std::max(1e-4f, post_shift_time_);
        clutch_time_ = std::max(1e-4f, std::min(std::max(clutch_time_, 0.0f), 0.9f * shift_time_));
        stall_rpm_ = std::min(std::max(stall_rpm_, 0.0f), 0.9f * idle_rpm_);
        if (type_ == 'c' || type_ == 'e') { if (clutch_force_ < 0) clutch_force_ = 5000.0f; }
        else if (clutch_force_ < 0) clutch_force_ = 10000.0f;
        electric_ = (type_ == 'e');

        tcase_ratio_ = 1.0f;
        air_pressure_ = 0.0f;
        has_air_ = (type_ == 't');
        has_turbo_ = d.has_turbo || (type_ == 't');
        turbo_new_ = d.has_turbo;
        for (int i = 0; i < 4; i++) { turbo_rpm_[i] = 0; turbo_bov_rpm_[i] = 0; turbo_addi_tq_[i] = 0; }
        bov_pending_ = wg_pending_ = backfire_pending_ = false;
        turbo_flutters_ = false;
        if (d.has_turbo)
        {
            turbo_ver_ = d.turbo_ver;
            num_turbos_ = std::max(1, std::min(4, d.num_turbos));
            turbo_inertia_ = std::max(0.05f, d.turbo_inertia);
            turbo_op_rpm_ = (d.t_p2 != 9999.0f && d.t_p2 > 0.0f) ? d.t_p2 : 0.0f;
            if (turbo_ver_ == 1)
            {
                max_turbo_rpm_ = 200000.0f;
                for (int i = 0; i < num_turbos_; i++) turbo_addi_tq_[i] = d.t_p1 / (float)num_turbos_;
            }
            else
            {
                max_turbo_rpm_ = std::max(10000.0f, d.t_p1 * 10000.0f);
                has_bov_ = (d.t_p3 == 1.0f);
                min_bov_psi_ = (d.t_p3 != 9999.0f) ? d.t_p4 : 11.0f;
                has_wg_ = (d.t_p5 == 1.0f);
                min_wg_psi_ = (d.t_p6 != 9999.0f) ? (d.t_p6 * 10000.0f) : 200000.0f;
                if (d.t_p7 != 9999.0f) { wg_thr_n_ = 1.0f - d.t_p7; wg_thr_p_ = 1.0f + d.t_p7; }
                has_antilag_ = (d.t_p8 == 1.0f);
                antilag_chance_ = (d.t_p9 != 9999.0f) ? d.t_p9 : 0.9975f;
                antilag_min_rpm_ = (d.t_p10 != 9999.0f) ? d.t_p10 : 3000.0f;
                antilag_pwr_ = (d.t_p11 != 9999.0f) ? d.t_p11 : 170.0f;
            }
        }
        else { max_turbo_rpm_ = 200000.0f; num_turbos_ = 1; }
        gearbox_mode_ = GB_AUTO;
        shift_sound_pending_ = gearslide_pending_ = air_purge_pending_ = false;
        starter_ = false;
        if (start_running) startEngine();
        else offStart();
    }

    // --- вход ---
    void setAcc(float v) { cur_acc_ = v; }
    void autoSetAcc(float v) { auto_cur_acc_ = v; if (!shifting_) setAcc(v); }
    void setWheelSpin(float rpm) { cur_wheel_rev_ = rpm; }
    void setBrake(float b) { brake_ = b; }
    void setRefWheelRevs(float rpm) { ref_wheel_rev_ = rpm; }
    void autoShiftSet(AutoSelect m)
    {
        autoselect_ = m;
        if (electric_ && autoselect_ > DRIVE) autoselect_ = DRIVE;
        updateShifts();
    }
    void syncFromOrig(float rpm, int gear, float clutch, float torque, bool running, bool contact, float acc, float turboPsiVal = 0.0f, int gbMode = -1) {
        if (gbMode >= 0 && gbMode <= 2) gearbox_mode_ = static_cast<GearboxMode>(gbMode);
        cur_rpm_ = rpm; cur_gear_ = gear; cur_clutch_ = clutch; cur_clutch_torque_ = torque;
        running_ = running; contact_ = contact; cur_acc_ = acc;
        if (turboPsiVal > 0.0f) { has_turbo_ = true; turbo_new_ = false; turbo_rpm_[0] = turboPsiVal * 10000.0f; }
    }
    void setManualClutch(float val)
    {
        if (gearbox_mode_ >= GB_MANUAL)
        {
            val = std::min(1.0f, std::max(0.0f, val));
            cur_clutch_ = 1.0f - val;
        }
    }
    void setTCaseRatio(float ratio)
    {
        if (ratio < 1.0f) return;
        for (float& gr : gear_ratios_) gr /= tcase_ratio_;
        tcase_ratio_ = ratio;
        for (float& gr : gear_ratios_) gr *= tcase_ratio_;
    }
    void toggleContact() { contact_ = !contact_; }
    void setContact(bool c) { contact_ = c; }
    bool submerged_ = false;
    void setStarter(bool s) { starter_ = (s && contact_ && !running_ && !submerged_); }
    void startEngine()
    {
        offStart();
        contact_ = true; cur_rpm_ = idle_rpm_; running_ = true;
        if (gearbox_mode_ <= GB_SEMI_AUTO) cur_gear_ = 1;
        if (gearbox_mode_ == GB_AUTO) autoselect_ = DRIVE;
    }
    void offStart()
    {
        air_pressure_ = 0.0f; autoselect_ = MANUALMODE;
        contact_ = false; starter_ = false;
        cur_acc_ = cur_clutch_ = cur_clutch_torque_ = cur_rpm_ = 0.0f;
        cur_gear_ = 0; post_shifting_ = 0; running_ = false; shifting_ = 0; shift_val_ = 0;
        if (gearbox_mode_ == GB_AUTO) autoselect_ = NEUTRAL;
    }
    void stopEngine() { running_ = false; }
    void setSubmerged(bool s) { submerged_ = s; if (s && !electric_) { running_ = false; starter_ = false; cur_rpm_ = std::min(cur_rpm_, 120.0f); } }
    void setGearboxMode(GearboxMode m)
    {
        gearbox_mode_ = m;
        if (gearbox_mode_ == GB_AUTO)
            autoselect_ = (cur_gear_ > 0) ? DRIVE : (cur_gear_ < 0 ? REAR : NEUTRAL);
        else
            autoselect_ = MANUALMODE;
    }
    void toggleGearboxMode() { setGearboxMode(static_cast<GearboxMode>(((int)gearbox_mode_ + 1) % 3)); }
    void setHydropumpWork(float w) { hydropump_work_ = w; }
    void shift(int val)
    {
        if (!val || cur_gear_ + val < -1 || cur_gear_ + val > num_gears_) return;
        if (gearbox_mode_ < GB_MANUAL) { shift_val_ = val; shifting_ = 1; shift_clock_ = 0.0f; }
        else
        {
            if (cur_clutch_ > 0.25f) gearslide_pending_ = true;
            else { shift_sound_pending_ = true; cur_gear_ += val; }
        }
    }
    void shiftTo(int g) { shift(g - cur_gear_); }

    // --- выход ---
    float torque() const { return cur_clutch_torque_; }     // момент на ведущих колёсах
    float rpm() const { return cur_rpm_; }
    int gear() const { return cur_gear_; }
    int numGears() const { return num_gears_; }
    float clutch() const { return cur_clutch_; }
    float acc() const { return cur_acc_; }
    bool running() const { return running_; }
    bool contact() const { return contact_; }
    bool starter() const { return starter_; }
    bool isElectric() const { return electric_; }
    GearboxMode gearboxMode() const { return gearbox_mode_; }
    AutoSelect autoselect() const { return autoselect_; }
    float maxRpm() const { return max_rpm_; }
    float idleRpm() const { return idle_rpm_; }
    float injectorRatio() const { return running_ ? std::max(idleMixture(), cur_acc_) : 0.0f; }
    bool isShifting() const { return shifting_ != 0; }
    float crankFactor() const
    {
        if (!running_ || !contact_) return 0.0f;
        float minW = idle_rpm_ * 1.1f;
        float den = max_rpm_ - minW;
        float r = (den > 1.0f) ? (cur_rpm_ - minW) / den : 1.0f;
        return 1.0f + 4.0f * std::min(1.0f, std::max(0.0f, r));
    }
    bool consumeShiftSound() { bool v = shift_sound_pending_; shift_sound_pending_ = false; return v; }
    bool consumeGearSlideSound() { bool v = gearslide_pending_; gearslide_pending_ = false; return v; }
    bool consumeAirPurgeSound() { bool v = air_purge_pending_; air_purge_pending_ = false; return v; }
    bool consumeBovSound() { bool v = bov_pending_; bov_pending_ = false; return v; }
    bool consumeWgSound() { bool v = wg_pending_; wg_pending_ = false; return v; }
    bool consumeBackfireSound() { bool v = backfire_pending_; backfire_pending_ = false; return v; }
    float turboRpm() const { return has_turbo_ ? turbo_rpm_[0] : 0.0f; }
    float turboPsi() const {
        if (!has_turbo_) return 0.0f;
        if (!turbo_new_) return turbo_rpm_[0] / 10000.0f;
        float s = 0; for (int i = 0; i < num_turbos_; i++) s += (has_bov_ ? turbo_bov_rpm_[i] : turbo_rpm_[i]) / 10000.0f;
        return s;
    }

    // Один шаг двигателя (Engine::UpdateEngine). do_update — раз за кадр, как в RoR.
    void update(float dt, bool do_update)
    {
        float acc = cur_acc_;
        acc = std::max(idleMixture(), acc);

        if (has_air_)
        {
            air_pressure_ += dt * cur_rpm_;
            if (air_pressure_ > 50000.0f) { air_purge_pending_ = true; air_pressure_ = 0.0f; }
        }

        if (has_turbo_)
        {
            if (!turbo_new_)
            {
                float ttq = -turbo_rpm_[0] / 200000.0f;
                if (turbo_rpm_[0] < 200000.0f && running_ && cur_acc_ > 0.06f)
                    ttq += 1.5f * cur_acc_ * (cur_rpm_ / std::max(1.0f, max_rpm_));
                else
                    ttq += 0.1f * (cur_rpm_ / std::max(1.0f, max_rpm_));
                turbo_rpm_[0] = std::max(0.0f, turbo_rpm_[0] + dt * ttq / 0.000003f);
            }
            else
            {
                float tin = 0.000003f * turbo_inertia_;
                for (int i = 0; i < num_turbos_; i++)
                {
                    float ttq = -turbo_rpm_[i] / max_turbo_rpm_;
                    float tbov = -turbo_bov_rpm_[i] / max_turbo_rpm_;
                    if (cur_rpm_ >= turbo_op_rpm_ && turbo_rpm_[i] <= max_turbo_rpm_ && running_ && acc > 0.06f)
                    {
                        if (has_wg_)
                        {
                            if (turbo_rpm_[i] < min_wg_psi_ * wg_thr_p_ && !turbo_flutters_)
                                ttq += 1.5f * acc * (cur_rpm_ / std::max(1.0f, max_rpm_));
                            else { turbo_flutters_ = true; wg_pending_ = true; }
                            if (turbo_flutters_ && turbo_rpm_[i] < min_wg_psi_ * wg_thr_n_) turbo_flutters_ = false;
                        }
                        else ttq += 1.5f * acc * (cur_rpm_ / std::max(1.0f, max_rpm_));
                    }
                    else
                    {
                        if (has_antilag_ && cur_rpm_ > antilag_min_rpm_ && acc < 0.1f)
                        {
                            ttq += (antilag_pwr_ * 0.005f) * (cur_rpm_ / std::max(1.0f, max_rpm_));
                            if ((step_al_++ % 97) == 0) backfire_pending_ = true;
                        }
                        else ttq += 0.1f * (cur_rpm_ / std::max(1.0f, max_rpm_));
                        if (has_bov_ && (turbo_bov_rpm_[i] / 10000.0f) >= min_bov_psi_ && acc < 0.15f)
                            bov_pending_ = true;
                    }
                    turbo_rpm_[i] = std::max(0.0f, turbo_rpm_[i] + dt * ttq / tin);
                    if (has_bov_)
                    {
                        if (acc > 0.15f) turbo_bov_rpm_[i] = turbo_rpm_[i];
                        else turbo_bov_rpm_[i] = std::max(0.0f, turbo_bov_rpm_[i] + dt * tbov / (tin * 0.35f));
                    }
                }
            }
        }

        float totaltorque = 0.0f;
        // торможение двигателем
        if (running_ && contact_) totaltorque += braking_torque_ * cur_rpm_ / max_rpm_ * (1.0f - cur_acc_);
        else if (!contact_ || !starter_) totaltorque += braking_torque_;

        if (cur_rpm_ > 100.0f && hydropump_work_ > 0.0f)
            totaltorque -= 8.0f * hydropump_work_ / (cur_rpm_ * 0.105f * dt);

        if (running_ && contact_ && cur_rpm_ < max_rpm_ * 1.25f)
        {
            cur_engine_torque_ = enginePower(cur_rpm_) * acc;
            totaltorque += cur_engine_torque_;
        }
        // заглохание
        if (!electric_ && running_ && cur_rpm_ < stall_rpm_) running_ = false;
        // запуск стартером (порт Engine::UpdateEngine)
        if (contact_ && !running_ && !submerged_)
        {
            if (electric_) { if (starter_) running_ = true; }
            else
            {
                if (cur_rpm_ < idle_rpm_)
                {
                    if (starter_)
                        totaltorque += engine_torque_ * std::exp(-2.7f * cur_rpm_ / std::max(1.0f, idle_rpm_)) - braking_torque_;
                }
                else { running_ = true; starter_ = false; }
            }
        }
        // сцепление
        if (cur_gear_) totaltorque -= cur_clutch_torque_ / gear_ratios_[cur_gear_ + 1];
        // интегрирование
        cur_rpm_ += dt * totaltorque / std::max(0.1f, inertia_);
        // момент сцепления
        if (cur_gear_)
        {
            float force_threshold = 1.5f * std::max(engine_torque_, enginePower(cur_rpm_)) * std::fabs(gear_ratios_[2]);
            float spinner = cur_rpm_ / gear_ratios_[cur_gear_ + 1];
            cur_clutch_torque_ = (spinner - cur_wheel_rev_) * cur_clutch_ * clutch_force_;
            cur_clutch_torque_ = std::min(std::max(cur_clutch_torque_, -force_threshold), force_threshold);
            cur_clutch_torque_ *= 1.0f - std::exp(-std::fabs(spinner - cur_wheel_rev_));
        }
        else cur_clutch_torque_ = 0.0f;
        cur_rpm_ = std::max(0.0f, cur_rpm_);

        if (gearbox_mode_ < GB_MANUAL)
        {
            if (shifting_)
            {
                shift_clock_ += dt;
                if (shift_val_)
                {
                    float declutch = std::min(shift_time_ - clutch_time_, clutch_time_);
                    if (shift_clock_ <= declutch)
                    {
                        float ratio = (declutch > 1e-5f) ? std::pow(1.0f - (shift_clock_ / declutch), 2) : 0.0f;
                        cur_clutch_ = std::min(ratio, cur_clutch_);
                        cur_acc_ = std::min(ratio, auto_cur_acc_);
                    }
                    else
                    {
                        shift_sound_pending_ = true;
                        if (autoselect_ != NEUTRAL)
                        {
                            cur_gear_ += shift_val_;
                            cur_gear_ = std::max(-1, std::min(cur_gear_, num_gears_));
                        }
                        shift_val_ = 0;
                    }
                }
                if (shift_clock_ > shift_time_)
                {
                    setAcc(auto_cur_acc_);
                    shifting_ = 0; post_shifting_ = 1; post_shift_clock_ = 0.0f;
                }
                else if (!shift_val_ && cur_gear_ && shift_clock_ >= (shift_time_ - clutch_time_))
                {
                    float timer = shift_clock_ - (shift_time_ - clutch_time_);
                    float ratio = (clutch_time_ > 1e-5f) ? std::sqrt(std::max(0.0f, timer / clutch_time_)) : 1.0f;
                    cur_acc_ = (auto_cur_acc_ / 2.0f) * ratio;
                }
            }
            if (post_shifting_)
            {
                post_shift_clock_ += dt;
                if (post_shift_clock_ > post_shift_time_) post_shifting_ = 0;
                else if (auto_cur_acc_ > 0.0f)
                {
                    float ratio = post_shift_clock_ / post_shift_time_;
                    cur_acc_ = (auto_cur_acc_ / 2.0f) + (auto_cur_acc_ / 2.0f) * ratio;
                }
                else if (cur_gear_)
                {
                    float spinner = cur_rpm_ / gear_ratios_[cur_gear_ + 1];
                    if (cur_wheel_rev_ > spinner)
                        cur_clutch_ = std::max(cur_clutch_, std::sqrt(post_shift_clock_ / post_shift_time_));
                }
            }
            float declutchRPM = min_rpm_ * 0.75f + stall_rpm_ * 0.25f;
            if (cur_gear_ == 0 || cur_rpm_ < declutchRPM) cur_clutch_ = 0.0f;
            else if (cur_rpm_ < min_rpm_ && min_rpm_ > declutchRPM)
            {
                float c = (cur_rpm_ - declutchRPM) / (min_rpm_ - declutchRPM);
                cur_clutch_ = std::min(c * c, cur_clutch_);
            }
            else if (!shift_val_ && cur_rpm_ > min_rpm_ && cur_clutch_ < 1.0f)
            {
                float threshold = 1.5f * enginePower(cur_rpm_) * std::fabs(gear_ratios_[2]);
                float spinner = cur_rpm_ / gear_ratios_[cur_gear_ + 1];
                float clutchTorque = (spinner - cur_wheel_rev_) * clutch_force_;
                float reTorque = std::min(std::max(clutchTorque, -threshold), threshold) / gear_ratios_[cur_gear_ + 1];
                float range = (max_rpm_ - min_rpm_) * 0.4f * std::sqrt(std::max(0.2f, acc));
                float powerRatio = std::min((cur_rpm_ - min_rpm_) / range, 1.0f);
                float engineTorque = enginePower(cur_rpm_) * std::min(cur_acc_, 0.9f) * powerRatio;
                float torqueDiff = std::min(engineTorque, std::fabs(reTorque));
                float c = (std::fabs(reTorque) > 1e-5f) ? (torqueDiff / reTorque) : 1.0f;
                cur_clutch_ = std::max(cur_clutch_, c);
            }
            cur_clutch_ = std::max(0.0f, std::min(1.0f, cur_clutch_));
        }

        if (do_update && !shifting_ && !post_shifting_) autoShiftLogic(acc);
    }

private:
    float enginePower(float rpm) const
    {
        float tq = 1.0f;
        if (!curve_.empty())
        {
            if (curve_.size() == 1) tq = curve_[0].second;
            else
            {
                float mn = curve_.front().first, mx = curve_.back().first;
                if (mn == mx) tq = curve_[0].second;
                else
                {
                    float x = std::min(std::max(rpm, mn), mx);
                    size_t i = 1;
                    while (i + 1 < curve_.size() && curve_[i].first < x) i++;
                    float x0 = curve_[i - 1].first, x1 = curve_[i].first;
                    float t = (x1 > x0) ? (x - x0) / (x1 - x0) : 0.0f;
                    tq = curve_[i - 1].second + (curve_[i].second - curve_[i - 1].second) * t;
                }
            }
        }
        float at = 0.0f;
        if (has_turbo_ && turbo_new_)
        {
            if (turbo_ver_ == 1) { for (int i = 0; i < num_turbos_; i++) at += turbo_addi_tq_[i] * (turbo_rpm_[i] / max_turbo_rpm_); }
            else at = ((turboPsi() * 6.8f) * engine_torque_) / 100.0f;
        }
        return engine_torque_ * tq + at;
    }
    float idleMixture() const { return cur_rpm_ <= idle_rpm_ ? max_idle_mixture_ : min_idle_mixture_; }

    void updateShifts()
    {
        if (autoselect_ == MANUALMODE) return;
        if (autoselect_ == REAR) cur_gear_ = -1;
        else if (autoselect_ == NEUTRAL) cur_gear_ = 0;
        else if (autoselect_ == ONE) cur_gear_ = 1;
        else
        {
            int g = 1;
            while (g < num_gears_ && cur_wheel_rev_ > 0.0f && cur_wheel_rev_ * gear_ratios_[g + 1] > max_rpm_ - 100.0f) g++;
            cur_gear_ = g;
            if (autoselect_ == TWO) cur_gear_ = std::min(cur_gear_, 2);
        }
    }

    // Блок «gear hack» из UpdateEngine: когда переключать передачи
    void autoShiftLogic(float acc)
    {
        if (!(!electric_ && gearbox_mode_ == GB_AUTO && (autoselect_ == DRIVE || autoselect_ == TWO) && cur_gear_ > 0)) return;
        const float* gr = gear_ratios_.data();
        if ((cur_rpm_ > max_rpm_ - 100.0f && cur_gear_ > 1) || cur_wheel_rev_ * gr[cur_gear_ + 1] > max_rpm_ - 100.0f)
        {
            if ((autoselect_ == DRIVE && cur_gear_ < num_gears_ && cur_clutch_ > 0.99f) ||
                (autoselect_ == TWO && cur_gear_ < std::min(2, num_gears_)))
            {
                kickdown_delay_ = 100;
                shift(1);
            }
        }
        else if (cur_gear_ > 1 && ref_wheel_rev_ * gr[cur_gear_] < max_rpm_ &&
                 (cur_rpm_ < min_rpm_ ||
                  (cur_rpm_ < min_rpm_ + shift_behaviour_ * half_range_ / 2.0f &&
                   enginePower(cur_wheel_rev_ * gr[cur_gear_]) > enginePower(cur_wheel_rev_ * gr[cur_gear_ + 1]))))
        {
            shift(-1);
        }
        int newGear = cur_gear_;
        rpms_.push_front(cur_rpm_); accs_.push_front(acc); brakes_.push_front(brake_);
        float avgRPM50 = 0, avgRPM200 = 0, avgAcc50 = 0, avgAcc200 = 0, avgBrake50 = 0, avgBrake200 = 0;
        for (size_t i = 0; i < accs_.size(); i++)
        {
            if (i < 50) { avgRPM50 += rpms_[i]; avgAcc50 += accs_[i]; avgBrake50 += brakes_[i]; }
            avgRPM200 += rpms_[i]; avgAcc200 += accs_[i]; avgBrake200 += brakes_[i];
        }
        float n50 = (float)std::min<size_t>(rpms_.size(), 50);
        avgRPM50 /= n50; avgAcc50 /= n50; avgBrake50 /= n50;
        avgRPM200 /= (float)rpms_.size(); avgAcc200 /= (float)accs_.size(); avgBrake200 /= (float)brakes_.size();
        (void)avgRPM50;

        if (avgAcc50 > 0.8f || avgAcc200 > 0.8f || avgBrake50 > 0.8f || avgBrake200 > 0.8f)
            shift_behaviour_ = std::min(shift_behaviour_ + 0.01f, 1.0f);
        else if (acc < 0.5f && avgAcc50 < 0.5f && avgAcc200 < 0.5f && brake_ < 0.5f && avgBrake50 < 0.5f && avgBrake200 < 0.5f)
            shift_behaviour_ /= 1.01f;

        auto better = [&](int g) {
            return enginePower(cur_wheel_rev_ * gr[g]) * gr[g] > enginePower(cur_wheel_rev_ * gr[g + 1]) * gr[g + 1];
        };
        if (avgAcc50 > 0.8f && cur_rpm_ < max_rpm_ - third_range_)
        {
            while (newGear > 1 && cur_wheel_rev_ * gr[newGear] < max_rpm_ - third_range_ && better(newGear)) newGear--;
        }
        else if (avgAcc50 > 0.6f && acc < 0.8f && acc > avgAcc50 + 0.1f && cur_rpm_ < min_rpm_ + half_range_)
        {
            if (newGear > 1 && cur_wheel_rev_ * gr[newGear] < min_rpm_ + half_range_ && better(newGear)) newGear--;
        }
        else if (avgAcc50 > 0.4f && acc < 0.8f && acc > avgAcc50 + 0.1f && cur_rpm_ < min_rpm_ + half_range_)
        {
            if (newGear > 1 && cur_wheel_rev_ * gr[newGear] < min_rpm_ + third_range_ && better(newGear)) newGear--;
        }
        else if (cur_gear_ < (autoselect_ == TWO ? std::min(2, num_gears_) : num_gears_) &&
                 avgBrake200 < 0.2f && acc < std::min(avgAcc200 + 0.1f, 1.0f) && cur_rpm_ > avgRPM200 - full_range_ / 20.0f)
        {
            if (avgAcc200 < 0.6f && avgAcc200 > 0.4f && cur_rpm_ > min_rpm_ + third_range_ && cur_rpm_ < max_rpm_ - third_range_)
            {
                if (cur_wheel_rev_ * gr[newGear + 2] > min_rpm_ + third_range_) newGear++;
            }
            else if (avgAcc200 < 0.4f && avgAcc200 > 0.2f && cur_rpm_ > min_rpm_ + third_range_)
            {
                if (cur_wheel_rev_ * gr[newGear + 2] > min_rpm_ + third_range_ / 2.0f) newGear++;
            }
            else if (avgAcc200 < 0.2f && cur_rpm_ > min_rpm_ + third_range_ / 2.0f && cur_rpm_ < min_rpm_ + half_range_)
            {
                if (cur_wheel_rev_ * gr[newGear + 2] > min_rpm_ + third_range_ / 2.0f) newGear++;
            }
            if (newGear > cur_gear_)
            {
                upshift_delay_++;
                if (upshift_delay_ <= 100 * shift_behaviour_) newGear = cur_gear_;
            }
            else upshift_delay_ = 0;
        }
        if (newGear < cur_gear_ && kickdown_delay_ > 0) newGear = cur_gear_;
        kickdown_delay_ = std::max(0, kickdown_delay_ - 1);
        if ((newGear < cur_gear_ && std::fabs(cur_wheel_rev_ * (gr[newGear + 1] - gr[cur_gear_ + 1])) > third_range_ / 6.0f) ||
            (newGear > cur_gear_ && std::fabs(cur_wheel_rev_ * (gr[newGear + 1] - gr[cur_gear_ + 1])) > third_range_ / 3.0f))
            shiftTo(newGear);
        if (accs_.size() > 200) { rpms_.pop_back(); accs_.pop_back(); brakes_.pop_back(); }

        // защита от перекрутки
        if (cur_gear_ != 0)
        {
            if (std::fabs(cur_wheel_rev_ * gr[cur_gear_ + 1]) > max_rpm_ * 1.25f)
            {
                float c = 1.0f / (1.0f + std::fabs(cur_wheel_rev_ * gr[cur_gear_ + 1] - max_rpm_ * 1.25f) / 2.0f);
                cur_clutch_ = std::min(c, cur_clutch_);
            }
            if (cur_gear_ * cur_wheel_rev_ < -10.0f)
            {
                float c = 1.0f / (1.0f + std::fabs(-10.0f - cur_gear_ * cur_wheel_rev_) / 2.0f);
                cur_clutch_ = std::min(c, cur_clutch_);
            }
        }
    }

    // параметры
    float engine_torque_ = 0, diff_ratio_ = 1, tcase_ratio_ = 1.0f, min_rpm_ = 1000, max_rpm_ = 6000, braking_torque_ = 0;
    float idle_rpm_ = 800, stall_rpm_ = 300, inertia_ = 10, clutch_force_ = 10000;
    float clutch_time_ = 0.2f, shift_time_ = 0.5f, post_shift_time_ = 0.2f;
    float max_idle_mixture_ = 0.1f, min_idle_mixture_ = 0.0f;
    float full_range_ = 0, third_range_ = 0, half_range_ = 0;
    char type_ = 't'; bool electric_ = false, has_air_ = false;
    int num_gears_ = 0;
    std::vector<float> gear_ratios_;           // [R, N, 1, 2, ...], уже умножены на главную пару
    std::vector<std::pair<float, float>> curve_;
    // состояние
    bool contact_ = true, running_ = true, starter_ = false;
    bool shift_sound_pending_ = false, gearslide_pending_ = false, air_purge_pending_ = false;
    float cur_rpm_ = 0, cur_acc_ = 0, auto_cur_acc_ = 0, cur_clutch_ = 0, cur_clutch_torque_ = 0, cur_engine_torque_ = 0;
    float cur_wheel_rev_ = 0, ref_wheel_rev_ = 0, brake_ = 0, air_pressure_ = 0.0f, hydropump_work_ = 0.0f;
    int cur_gear_ = 0;
    GearboxMode gearbox_mode_ = GB_AUTO;
    AutoSelect autoselect_ = DRIVE;
    int shifting_ = 0, shift_val_ = 0, post_shifting_ = 0;
    float shift_clock_ = 0, post_shift_clock_ = 0, shift_behaviour_ = 0;
    int kickdown_delay_ = 0, upshift_delay_ = 0;
    std::deque<float> rpms_, accs_, brakes_;
    bool has_turbo_ = false, turbo_new_ = false, has_bov_ = false, has_wg_ = false, turbo_flutters_ = false, has_antilag_ = false;
    bool bov_pending_ = false, wg_pending_ = false, backfire_pending_ = false;
    int turbo_ver_ = 1, num_turbos_ = 1, step_al_ = 0;
    float turbo_inertia_ = 1.0f, max_turbo_rpm_ = 200000.0f, turbo_op_rpm_ = 0.0f;
    float min_bov_psi_ = 11.0f, min_wg_psi_ = 200000.0f, wg_thr_n_ = 0.9f, wg_thr_p_ = 1.1f;
    float antilag_chance_ = 0.9975f, antilag_min_rpm_ = 3000.0f, antilag_pwr_ = 170.0f;
    float turbo_rpm_[4]{}, turbo_bov_rpm_[4]{}, turbo_addi_tq_[4]{};
};

} // namespace mini
