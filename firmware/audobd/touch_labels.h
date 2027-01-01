// Names, graph ranges and reference bands for every reading the touch gauge
// can show. Ranges and bands are in display-base units: C, gauge kPa, km/h, %.
#pragma once
#include <math.h>
#include "gauge_signal.h"

struct TouchLabel{
 uint8_t id;const char *name,*title;
 float lo,hi,bandLo,bandHi;                   // no band: NAN
};
// Choice order on the gauge: the groups and the order of signals/views.toml, with
// the calculated readings after the ones they come from. A ? marks a likely reading.
inline constexpr TouchLabel TOUCH_LABEL[]={
#define NB NAN,NAN
 // Everyday
 {SIG_ENGINE_SPEED,"RPM","Engine speed",0,7200,NB},
 {SIG_VEHICLE_SPEED,"Speed","Speed",0,200,NB},
 {SIG_GEAR_UDS,"Gear","Gear",0,10,NB},
 {SIG_BOOST_ACTUAL_A,"Boost","Boost",-90,100,NB},
 {SIG_DID_39C1,"Boost set?","Boost target",-90,100,NB},
 {SIG_DID_437C,"Torque","Engine torque",-50,600,NB},
 {SIG_PEDAL_D,"Pedal","Gas pedal",0,100,NB},
 {SIG_COOLANT_TEMP,"Coolant","Coolant temperature",-10,125,82,106},
 {SIG_OIL_TEMP,"Oil","Oil temperature",-10,150,80,118},
 {SIG_ATF_TEMP,"Gearbox","Gearbox fluid",-10,130,65,105},
 {SIG_CHARGE_AIR_TEMP_B1S1,"Charge air","Charge air temperature",-10,90,5,60},
 {SIG_INTAKE_AIR_TEMP_B1S1,"Intake","Intake air",-20,80,-15,50},
 {SIG_AMBIENT_TEMP,"Outside","Outside air",-20,45,NB},
 {SIG_FUEL_LEVEL,"Fuel","Fuel level",0,100,NB},
 {SIG_CONTROL_MODULE_VOLTAGE,"Volts","Charging voltage",11,15.5f,13.2f,15},
 // Power and torque
 {SIG_LOAD_CALCULATED,"Load","Engine load",0,100,NB},
 {SIG_LOAD_ABSOLUTE,"Abs load","Absolute load",0,200,NB},
 {SIG_OIL_PRESSURE_UDS,"Drag","Engine drag torque",0,80,NB},
 {SIG_DID_209B,"Accessory","Accessory torque",0,80,NB},
 {SIG_DID_2017,"A/C load","A/C compressor torque",-20,0,NB},
 {SIG_DID_437D,"Idle torque","Idle control torque",-20,20,NB},
 {SIG_DID_588D,"Intake corr","Intake temperature correction",90,110,NB},
 {SIG_RUN_TIME,"Run time","Time since start",0,7200,NB},
 // Boost and air
 {SIG_MAP_UDS,"Manifold","Manifold pressure, absolute",0,250,NB},
 {SIG_DID_2029,"Pre-throttle","Pressure before throttle",0,110,NB},
 {SIG_COMPRESSOR_INLET_PRESSURE_A,"Inlet","Supercharger inlet pressure",0,110,NB},
 {SIG_BARO_PRESSURE,"Baro","Outside air pressure",70,110,NB},
 {SIG_DID_2981,"Bypass set?","Supercharger bypass target",0,100,NB},
 {SIG_DID_2982,"Bypass?","Supercharger bypass flap",0,100,NB},
 {SIG_THROTTLE_POSITION,"Throttle","Throttle plate",0,100,NB},
 {SIG_THROTTLE_COMMANDED,"Throttle set","Throttle target",0,100,NB},
 {SIG_DID_2032,"Airflow","Airflow",0,1400,NB},
 {SIG_DID_29D1,"Air/stroke","Air per stroke",0,330,NB},
 {SIG_DID_4190,"Air used","Air used since start",0,330,NB},
 {SIG_DID_3974,"Runners","Intake runner flaps",0,1,NB},
 {SIG_DID_206A,"Runner 1","Runner flap 1 position",0,100,NB},
 {SIG_DID_206C,"Runner 2","Runner flap 2 position",0,100,NB},
 {SIG_PEDAL_E,"Pedal E","Pedal sensor E",0,100,NB},
 {SIG_THROTTLE_RELATIVE,"Throttle rel","Relative throttle",0,100,NB},
 {SIG_THROTTLE_POSITION_B,"Throttle B","Throttle sensor B",0,100,NB},
 {SIG_DID_29C8,"Runner 1 V","Runner flap 1 sensor",0,5,NB},
 {SIG_DID_29C9,"Runner 2 V","Runner flap 2 sensor",0,5,NB},
 // Fuel
 {SIG_LAMBDA_B1S1,"Lambda","Lambda, measured",.7f,1.3f,NB},
 {SIG_LAMBDA_B2S1,"Lambda 2","Lambda, bank 2",.7f,1.3f,NB},
 {SIG_LAMBDA_COMMANDED,"Target","Lambda, target",.7f,1.3f,NB},
 {SIG_FUEL_RAIL_PRESSURE,"Rail","Rail pressure",0,25000,NB},
 {SIG_RAIL_PRESSURE_TARGET,"Rail set","Rail pressure target",0,25000,NB},
 {SIG_DID_2025,"Low side?","Low-side fuel pressure",0,800,NB},
 {SIG_DID_2932,"Low set?","Low-side fuel target",0,800,NB},
 {SIG_STFT_B1,"Short 1","Short-term trim, bank 1",-25,25,-10,10},
 {SIG_LTFT_B1,"Long 1","Long-term trim, bank 1",-25,25,-10,10},
 {SIG_STFT_B2,"Short 2","Short-term trim, bank 2",-25,25,-10,10},
 {SIG_LTFT_B2,"Long 2","Long-term trim, bank 2",-25,25,-10,10},
 {SIG_DID_2097,"Fuel/stroke","Fuel per stroke",0,120,NB},
 {SIG_FUEL_SYSTEM_STATUS,"Fuel loop","Fuel system status",0,16,NB},
 {SIG_DID_40DB,"Low side V","Low-side fuel sensor",0,5,NB},
 {SIG_DID_51D8,"Tank","Fuel in tank",0,75,NB},
 {SIG_O2_B1S1_CURRENT,"O2 mA 1","O2 sensor current, bank 1",-3,3,NB},
 {SIG_O2_B2S1_CURRENT,"O2 mA 2","O2 sensor current, bank 2",-3,3,NB},
 {SLOT_TRIM_1,"Trim 1","Total fuel trim, bank 1",-25,25,-10,10},
 {SLOT_TRIM_2,"Trim 2","Total fuel trim, bank 2",-25,25,-10,10},
 {SLOT_MIXTURE,"Mixture","Mixture against target",-15,15,-5,5},
 {SLOT_RAIL_GAP,"Rail diff","Rail pressure against target",-3000,3000,NB},
 // Ignition and knock
 {SIG_IGNITION_TIMING,"Timing","Spark timing",-5,45,NB},
 {SIG_TIMING_RETARD_CYL1,"Knock 1?","Knock retard, cylinder 1",-12,0,NB},
 {SIG_TIMING_RETARD_CYL2,"Knock 2?","Knock retard, cylinder 2",-12,0,NB},
 {SIG_TIMING_RETARD_CYL3,"Knock 3?","Knock retard, cylinder 3",-12,0,NB},
 {SIG_TIMING_RETARD_CYL4,"Knock 4?","Knock retard, cylinder 4",-12,0,NB},
 {SIG_TIMING_RETARD_CYL5,"Knock 5?","Knock retard, cylinder 5",-12,0,NB},
 {SIG_TIMING_RETARD_CYL6,"Knock 6?","Knock retard, cylinder 6",-12,0,NB},
 // Temperatures and cooling
 {SIG_CHARGE_AIR_TEMP_B2S1,"Charge 2","Charge air, bank 2",-10,90,5,60},
 {SIG_OIL_TEMP_CALCULATED,"Oil calc","Oil temperature, calculated",-10,150,80,118},
 {SIG_DID_296F,"Exhaust 1?","Exhaust temp, bank 1",0,1000,NB},
 {SIG_DID_468D,"Exhaust 2?","Exhaust temp, bank 2",0,1000,NB},
 {SIG_FAN_1_ACTIVATION,"Fan 1","Radiator fan 1",0,100,NB},
 {SIG_FAN_2_ACTIVATION,"Fan 2","Radiator fan 2",0,100,NB},
 {SIG_DID_421C,"IC pump","Intercooler pump",0,100,NB},
 {SIG_DID_3D73,"Water pump","Main coolant pump",0,133,NB},
 {SLOT_OVER,"Heat soak","Charge air over outside",0,60,NB},
 {SLOT_FAN_AVERAGE,"Fans","Radiator fans",0,100,NB},
 // Gearbox
 {SIG_TRANSMISSION_MODULE_TEMP,"Gearbox ECU","Gearbox computer temperature",-10,130,NB},
 {SIG_TCU_DID_2131,"Slip","Converter slip",-500,2500,NB},
 {SIG_TCU_DID_2102,"Input rpm","Gearbox input speed",0,7000,NB},
 {SIG_TCU_DID_2103,"Output rpm","Gearbox output speed",0,7000,NB},
 {SIG_TCU_DID_2B1B,"Wheel 1","Wheel speed 1",0,200,NB},
 {SIG_TCU_DID_2B1C,"Wheel 2","Wheel speed 2",0,200,NB},
 {SIG_TCU_DID_2B1D,"Wheel 3","Wheel speed 3",0,200,NB},
 {SIG_TCU_DID_2B1E,"Wheel 4","Wheel speed 4",0,200,NB},
 // Misfires and self-tests
 {SIG_MISFIRE_CYL1,"Misfire 1?","Misfires, cylinder 1",0,20,NB},
 {SIG_MISFIRE_CYL2,"Misfire 2?","Misfires, cylinder 2",0,20,NB},
 {SIG_MISFIRE_CYL3,"Misfire 3?","Misfires, cylinder 3",0,20,NB},
 {SIG_MISFIRE_CYL4,"Misfire 4?","Misfires, cylinder 4",0,20,NB},
 {SIG_MISFIRE_CYL5,"Misfire 5?","Misfires, cylinder 5",0,20,NB},
 {SIG_MISFIRE_CYL6,"Misfire 6?","Misfires, cylinder 6",0,20,NB},
 {SIG_DID_20A2,"Oil pump","Oil pump stage",217,219,NB},
 {SIG_DID_20A3,"Oil switch","Oil pressure switches",0,3,NB},
 {SIG_DID_5122,"Leak test","Leak test outside temp",-20,45,NB},
 {SIG_DI_COUNT,"Injections","Direct injection count",0,9999999,NB},
 // Electrical
 {SIG_BATTERY_VOLTAGE_UDS,"Battery","Battery voltage",11,15.5f,NB},
 // Trip
 {SLOT_DRIVE_TIME,"Drive time","Time this drive",0,7200,NB},
 {SLOT_DISTANCE,"Distance","Distance this drive",0,200,NB},
 {SLOT_AVERAGE_SPEED,"Avg speed","Average speed this drive",0,200,NB},
 {SLOT_CLOCK,"Clock","Time of day",0,1440,NB},
#undef NB
};
constexpr uint8_t TOUCH_LABELS=sizeof(TOUCH_LABEL)/sizeof(TOUCH_LABEL[0]);
constexpr uint8_t TOUCH_GROUPS=SIG_GROUPS+1;
inline constexpr const char *TOUCH_GROUP[TOUCH_GROUPS]={"Everyday","Power","Boost and air","Fuel","Ignition","Temperatures","Gearbox","Misfires, tests","Electrical","Trip"};
constexpr uint8_t touchGroup(uint8_t id){
 return id<SIG_COUNT?SIG_GROUP[id]:id==SLOT_OVER||id==SLOT_FAN_AVERAGE?5:id<SLOT_DRIVE_TIME?3:SIG_GROUPS;
}
// Nine to a page, each group on pages of its own.
struct TouchPages{uint8_t count,first[32];};
constexpr TouchPages touchPages(){
 TouchPages p={};uint8_t on=0;
 for(uint8_t i=0;i<TOUCH_LABELS;i++){
  if(!i||on==9||touchGroup(TOUCH_LABEL[i].id)!=touchGroup(TOUCH_LABEL[i-1].id)){p.first[p.count++]=i;on=0;}
  on++;
 }
 p.first[p.count]=TOUCH_LABELS;return p;
}
inline constexpr TouchPages TOUCH_PAGES=touchPages();
inline const TouchLabel *touchLabel(uint8_t id){
 for(const auto &l:TOUCH_LABEL)if(l.id==id)return &l;
 return nullptr;
}

// Common codes on this engine, by their SAE standard definitions.
struct TouchCode{uint16_t code;const char *title;};
inline constexpr TouchCode TOUCH_CODE[]={
 {0x0087,"Fuel rail pressure too low"},
 {0x0088,"Fuel rail pressure too high"},
 {0x0106,"Manifold pressure out of range"},
 {0x0116,"Coolant sensor out of range"},
 {0x0128,"Coolant below thermostat temperature"},
 {0x0171,"Too lean, bank 1"},
 {0x0172,"Too rich, bank 1"},
 {0x0174,"Too lean, bank 2"},
 {0x0175,"Too rich, bank 2"},
 {0x0234,"Too much boost"},
 {0x0299,"Too little boost"},
 {0x0300,"Misfire, several cylinders"},
 {0x0301,"Misfire, cylinder 1"},
 {0x0302,"Misfire, cylinder 2"},
 {0x0303,"Misfire, cylinder 3"},
 {0x0304,"Misfire, cylinder 4"},
 {0x0305,"Misfire, cylinder 5"},
 {0x0306,"Misfire, cylinder 6"},
 {0x0420,"Catalyst efficiency low, bank 1"},
 {0x0430,"Catalyst efficiency low, bank 2"},
 {0x0441,"EVAP system, wrong purge flow"},
 {0x0442,"EVAP system, small leak"},
 {0x0455,"EVAP system, large leak"},
 {0x0456,"EVAP system, very small leak"},
 {0x0507,"Idle speed too high"},
 {0x0562,"System voltage low"},
 {0x0563,"System voltage high"},
 {0x2187,"Too lean at idle, bank 1"},
 {0x2189,"Too lean at idle, bank 2"},
};
inline const TouchCode *touchCode(uint32_t code){
 for(const auto &c:TOUCH_CODE)if(c.code==(code>>8))return &c;
 return nullptr;
}
