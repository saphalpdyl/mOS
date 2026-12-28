*** Settings ***
Resource          clab.robot.resource

Suite Setup       Deploy Lab
Suite Teardown    Destroy Lab


*** Variables ***
${LAB}    mos-nd-mos-only
${TOPO}    ${CURDIR}/nd-mos-only.clab.yml
${MOS2_MAC}        02:00:00:00:01:02
${MOS2_LL_ADDR}    fe80::ff:fe00:102


*** Test Cases ***
MOS learns neighbors automatically
    Wait Until Keyword Succeeds    2s    500ms    Neigh Should Be    ${MOS2_LL_ADDR}    ${MOS2_MAC}    STALE    yes


*** Keywords ***
Neigh Should Be
    [Arguments]    ${addr}    ${mac}    ${state}    ${router}=\\S+
    ${out}=    Mosctl    neigh list
    # INDEX IFACE ADDRESS MAC STATE ROUTER ADJ
    Should Match Regexp    ${out}    (?m)^\\d+\\s+.+?\\s+${addr}\\s+${mac}\\s+${state}\\s+${router}\\s
