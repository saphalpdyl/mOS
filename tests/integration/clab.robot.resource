*** Settings ***
Library    Process

*** Variables ***
${LAB}    mos-nd
${TOPO}    ${CURDIR}/nd-robot.clab.yml
${MOS_LL}    fe80::ff:fe00:101    # EUI-64 of ${MOS_MAC}
${MOS_MAC}    02:00:00:00:01:01

*** Keywords ***
Run On Node
    [Arguments]  ${node}    ${command}
    ${result}=    Run Process    docker     exec    clab-${LAB}-${node}    sh    -c    ${command}
    Log    ${result.stdout}
    Should Be Equal As Integers    ${result.rc}    0    msg=${command} failed: ${result.stderr}
    RETURN    ${result.stdout}

Mosctl
    [Arguments]    ${args}
    ${out}=    Run On Node    mos1    mosctl ${args}
    RETURN    ${out}

Deploy Lab
    ${result}=    Run Process    containerlab    deploy    -t    ${TOPO}    --reconfigure
    Should Be Equal As Integers    ${result.rc}    0    msg=${result.stderr}
    Wait Until Keyword Succeeds    120s    2s    Mosctl    lc start

Destroy Lab
    Run Process    containerlab    destroy    -t    ${TOPO}    --cleanup

Link Local Ready
    [Arguments]    ${node}
    ${out}=    Run On Node    ${node}    ip -6 addr show dev eth1 scope link
    Should Contain        ${out}    fe80::
    Should Not Contain    ${out}    tentative

Address Has DAD Failed
    [Arguments]    ${node}
    ${out}=    Run On Node    ${node}    ip -6 addr show dev eth1
    Should Contain    ${out}    dadfailed
