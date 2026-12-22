*** Settings ***
Resource    clab.robot.resource
Suite Setup    Deploy Lab
Suite Teardown    Destroy Lab

*** Test Cases ***
Host Answers Back
    ${out}    Run On Node    host1    hostname
    Should Not Be Empty    ${out}

NS Gets NA With Mac
    Wait Until Keyword Succeeds    30s    1s    Link Local Ready    host1
    ${out}=    Run On Node    host1    ndisc6 ${MOS_LL} eth1
    Should Contain    ${out}    ${MOS_MAC}

MOS learns neighbors
    ${out}=    Mosctl    neigh list
    # host1's MAC being checked here
    ${n}=    Get Count    ${out}    02:00:00:00:01:02
    Should Be Equal As Integers    ${n}    1

One RS Gets One RA
    ${out}=    Run On Node    host1    rdisc6 -m -r 1 -w 1500 eth1
    ${n}=    Get Count    ${out}    from ${MOS_LL}
    Should Be Equal As Integers    ${n}    1

One NS Gets One NA
    ${out}=    Run On Node    host1    ndisc6 -m -r 1 -w 1500 ${MOS_LL} eth1
    ${n}=    Get Count    ${out}    ${MOS_MAC}
    Should Be Equal As Integers    ${n}    1

NS For Foreign Target Is Ignored
    Run On Node    host1    ! ndisc6 -r 1 fe80::1:0:2 eth1
    Mosctl    lc show-cores

NS For Multicast Target Is Ignored
    Run On Node    host1    ! ndisc6 -r 1 ff02::1:ff00:2 eth1
    Mosctl    lc show-cores

DAD For Our Address Fails
    Run On Node    host1    ip -6 addr add ${MOS_LL}/64 dev eth1
    Wait Until Keyword Succeeds    10s    1s    Address Has DAD Failed    host1
    [Teardown]    Run On Node    host1    ip -6 addr del ${MOS_LL}/64 dev eth1

No Unspecified Neighbour
    ${out}=    Mosctl    neigh list
    Should Not Match Regexp    ${out}    (?m)^\\d+\\s+\\S+\\s+::\\s
