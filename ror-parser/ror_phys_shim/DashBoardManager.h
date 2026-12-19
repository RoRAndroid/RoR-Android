#pragma once
#include "RefCountingObject.h"
#include "ForwardDeclarations.h"
#include "BitFlags.h"
#include <string>
enum
{
    DC_MIN, // Used for validation

    DC_BOOL,
    DC_INT,
    DC_FLOAT,
    DC_CHAR,
    DC_INVALID,

    DC_MAX // Used for validation
};
enum DashData
{
    DD_ENGINE_RPM,
    DD_ENGINE_SPEEDO_KPH,      /// speedo in kilometer per hour
    DD_ENGINE_SPEEDO_MPH,      /// speedo in miles per hour
    DD_ENGINE_TURBO,           /// turbo gauge
    DD_ENGINE_IGNITION,
    DD_ENGINE_RUNNING,
    DD_ENGINE_OFF,
    DD_ENGINE_BATTERY,         /// battery lamp
    DD_ENGINE_CLUTCH_WARNING,  /// clutch warning lamp

    DD_ENGINE_GEAR,            /// current gear
    DD_ENGINE_NUM_GEAR,
    DD_ENGINE_GEAR_STRING,     /// string like "<current gear>/<max gear>"
    DD_ENGINE_AUTOGEAR_STRING, /// string like "P R N G"
    DD_ENGINE_AUTO_GEAR,       /// automatic gear

    DD_ENGINE_CLUTCH, // the engines clutch

    DD_BRAKE, // the brake application in % 0-1
    DD_ACCELERATOR, // accelerator pedal in %, 0-1

    DD_ROLL, // roll of the chassis
    DD_ROLL_CORR, // correction roll of the chassis
    DD_ROLL_CORR_ACTIVE, // correction rolling active

    DD_PITCH, /// chassis pitch

    DD_PARKINGBRAKE, /// parking brake status
    DD_LOCKED, /// locked lamp

    DD_LOW_PRESSURE, /// low pressure

    DD_TRACTIONCONTROL_MODE,
    DD_ANTILOCKBRAKE_MODE,
    DD_TIES_MODE, /// ties locked
    DD_CRUISECONTROL_ACTIVE,

    // water things
    DD_SCREW_THROTTLE_0, // throttle for screwprop 0
    DD_SCREW_THROTTLE_1,
    DD_SCREW_THROTTLE_2,
    DD_SCREW_THROTTLE_3,
    DD_SCREW_THROTTLE_4,
    DD_SCREW_THROTTLE_5, // if you add some, change DD_MAX_SCREWPROP and DD_SCREW_STEER_*

    DD_SCREW_STEER_0, // steering direction of screw 0
    DD_SCREW_STEER_1, // steering direction of screw 1
    DD_SCREW_STEER_2, // steering direction of screw 2
    DD_SCREW_STEER_3, // steering direction of screw 3
    DD_SCREW_STEER_4, // steering direction of screw 4
    DD_SCREW_STEER_5, // steering direction of screw 4,  if you add some, change DD_MAX_SCREWPROP and DD_SCREW_THROTTLE_*

    DD_WATER_DEPTH, // how much water is under the boat
    DD_WATER_SPEED, // speed in knots

    // airplane things
    DD_AEROENGINE_THROTTLE_0,
    DD_AEROENGINE_THROTTLE_1,
    DD_AEROENGINE_THROTTLE_2,
    DD_AEROENGINE_THROTTLE_3,
    DD_AEROENGINE_THROTTLE_4,
    DD_AEROENGINE_THROTTLE_5,

    DD_AEROENGINE_FAILED_0,
    DD_AEROENGINE_FAILED_1,
    DD_AEROENGINE_FAILED_2,
    DD_AEROENGINE_FAILED_3,
    DD_AEROENGINE_FAILED_4,
    DD_AEROENGINE_FAILED_5,

    DD_AEROENGINE_RPM_0,
    DD_AEROENGINE_RPM_1,
    DD_AEROENGINE_RPM_2,
    DD_AEROENGINE_RPM_3,
    DD_AEROENGINE_RPM_4,
    DD_AEROENGINE_RPM_5,

    DD_AIRSPEED, // speed in air

    DD_WING_AOA_0,
    DD_WING_AOA_1,
    DD_WING_AOA_2,
    DD_WING_AOA_3,
    DD_WING_AOA_4,
    DD_WING_AOA_5,

    DD_ALTITUDE,
    DD_ALTITUDE_STRING,

    DD_ODOMETER_TOTAL,
    DD_ODOMETER_USER,

    // Lights (mirrors RoRnet::Lightmask)

    DD_CUSTOM_LIGHT1,  //!< custom light 1 on
    DD_CUSTOM_LIGHT2,  //!< custom light 2 on
    DD_CUSTOM_LIGHT3,  //!< custom light 3 on
    DD_CUSTOM_LIGHT4,  //!< custom light 4 on
    DD_CUSTOM_LIGHT5,  //!< custom light 5 on
    DD_CUSTOM_LIGHT6,  //!< custom light 6 on
    DD_CUSTOM_LIGHT7,  //!< custom light 7 on
    DD_CUSTOM_LIGHT8,  //!< custom light 8 on
    DD_CUSTOM_LIGHT9,  //!< custom light 9 on
    DD_CUSTOM_LIGHT10, //!< custom light 10 on

    DD_HEADLIGHTS,
    DD_HIGHBEAMS,
    DD_FOGLIGHTS,
    DD_SIDELIGHTS,
    DD_BRAKE_LIGHTS,
    DD_REVERSE_LIGHT,
    DD_BEACONS,
    DD_LIGHTS_LEGACY,    //!< Alias of 'sidelights'

    DD_SIGNAL_TURNLEFT,  //!< Left blinker is lit.
    DD_SIGNAL_TURNRIGHT, //!< Right blinker is lit.
    DD_SIGNAL_WARNING,   //!< The warning-blink indicator is lit.

    DD_GUISETTING_SPEEDO,     //!< (char) Speedo texture name - from 'guisettings' section of truck file.
    DD_GUISETTING_TACHO,      //!< (char) Tacho texture name - from 'guisettings' section of truck file.
    DD_GUISETTING_HELP,       //!< (char) Help texture name - from 'guisettings' section of truck file.
    DD_GUISETTING_SPEEDO_KPH, //!< (float) Like `DD_ENGINE_SPEEDO_KPH`, but if 'speedoTexture' and 'speedoMax' in 'guisettings' are set, it overrides the 'vmax' attribute of the widget.
    DD_GUISETTING_TACHO_RPM,  //!< (float) Like `DD_ENGINE_RPM`, but if 'tachoTexture' and 'useMaxRPM' in 'guisettings' is set, it overrides the 'vmax' attribute of the widget.

    DD_MAX // This is the starting point for custom inputs
};
enum LoadDashBoardFlags
{
    LOADDASHBOARD_SCREEN_HUD = BITMASK(1), //!< Will be drawn to screen. Unless STACKABLE, it prevents the default dashboard from loading.
    LOADDASHBOARD_RTT_TEXTURE = BITMASK(2), //!< Will be drawn to texture. Unless STACKABLE, it prevents the default dashboard from loading.
    LOADDASHBOARD_RENDERDASH = BITMASK(3), //!< Will be drawn to texture in classic 'renderdash' format. Ignores STACKABLE flag.
    LOADDASHBOARD_STACKABLE = BITMASK(4) //!< Allows loading multiple dashboards at once (by default there's only one for screen and one for RTT).
};
#define DD_MAX_SCREWPROP  6
#define DD_MAX_AEROENGINE 6
#define DD_MAX_WING       6
#define DD_MAX_GEOMETRIC_ANIMATIONS 10
namespace RoR {
class RTTLayer;
class DashBoardManager : public RefCountingObject<DashBoardManager> {
public:
    DashBoardManager() = default;
    DashBoardManager(ActorPtr) {}
    void setBool(size_t, bool) {} bool _getBool(size_t) const { return false; }
    void setInt(size_t, int) {} int _getInt(size_t) const { return 0; }
    void setFloat(size_t, float) {} float _getFloat(size_t) const { return 0.f; }
    void setChar(size_t, char) {}
    void setChar(size_t, const char*) {}
    void setString(size_t, std::string const&) {}
    void setVisible(bool) {} void setEnabled(bool) {}
    void setEnabled(size_t, bool) {}
    void update(float) {} void updateFeatures() {}
    int registerCustomInput(std::string const&, int, float=0.f, float=1.f) { return 0; }
    int getLinkIDForName(std::string const&) { return -1; }
    bool loadDashBoard(std::string const&, BitMask_t, RTTLayer* = nullptr) { return false; }
    bool wasDashboardHudLoaded() const { return false; }
};
}
