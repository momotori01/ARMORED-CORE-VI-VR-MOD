// Standalone CPU checks. No OpenXR session, renderer or XInput hook.
#include "ignition.hpp"
#include "aux_cases.hpp"
#include "lever_cases.hpp"
#include "switch_pulse_cases.hpp"
#include "controls_contacts.hpp"

int main(){
    bool success=true;
    auto run=[&](const char* name,bool result){
        std::printf("%s %s\n",result?"PASS":"FAIL",name);
        success&=result;
    };
    run("levers",leverCases());
    run("ignition",ignitionTests());
    run("scan and purge",auxSwitchCases());
    run("pad delivery",switchPulseCases());
    run("crossing",control_tests::crossing());
    run("restart",control_tests::restart());
    run("duplicate sample",control_tests::duplicateSample());
    run("consecutive",control_tests::consecutive());
    run("grip exit",control_tests::gripExit());
    run("unread switch tracking loss",control_tests::pendingHandLoss());
    run("interrupted VR weapon",control_tests::interruptedWeapon());
    run("pause priority",control_tests::pausePriority());
    run("refresh rates",control_tests::cadence(true));
    return success?0:1;
}
