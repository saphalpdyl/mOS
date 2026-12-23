*** Settings ***
Resource    clab.robot.resource
Suite Setup    Deploy Lab
Suite Teardown    Destroy Lab
# RFC 4861 7.2.5. Rows: ID START S O LL -> STATE MAC ROUTER.
# A = the entry's own MAC, B = ${DIFF_MAC}. Every NA under test has R=1, so ROUTER
# "yes" means IsRouter was updated (case II) and "no" means it wasn't (case I).
Test Template    NA Row

*** Variables ***
${DIFF_MAC}    02:00:00:00:99:99

*** Test Cases ***    ID    START    S    O    LL    STATE    MAC    ROUTER
# Start STALE
STALE S0 O0 none    01    STALE    0    0    none    STALE    A    yes
STALE S0 O0 same    02    STALE    0    0    same    STALE    A    yes
STALE S0 O0 diff    03    STALE    0    0    diff    STALE    A    no
STALE S0 O1 none    04    STALE    0    1    none    STALE    A    yes
STALE S0 O1 same    05    STALE    0    1    same    STALE    A    yes
STALE S0 O1 diff    06    STALE    0    1    diff    STALE    B    yes
STALE S1 O0 none    07    STALE    1    0    none    REACHABLE    A    yes
STALE S1 O0 same    08    STALE    1    0    same    REACHABLE    A    yes
STALE S1 O0 diff    09    STALE    1    0    diff    STALE    A    no
STALE S1 O1 none    10    STALE    1    1    none    REACHABLE    A    yes
STALE S1 O1 same    11    STALE    1    1    same    REACHABLE    A    yes
STALE S1 O1 diff    12    STALE    1    1    diff    REACHABLE    B    yes
# Start REACHABLE
REACHABLE S0 O0 none    13    REACHABLE    0    0    none    REACHABLE    A    yes
REACHABLE S0 O0 same    14    REACHABLE    0    0    same    REACHABLE    A    yes
REACHABLE S0 O0 diff    15    REACHABLE    0    0    diff    STALE    A    no
REACHABLE S0 O1 none    16    REACHABLE    0    1    none    REACHABLE    A    yes
REACHABLE S0 O1 same    17    REACHABLE    0    1    same    REACHABLE    A    yes
REACHABLE S0 O1 diff    18    REACHABLE    0    1    diff    STALE    B    yes
REACHABLE S1 O0 none    19    REACHABLE    1    0    none    REACHABLE    A    yes
REACHABLE S1 O0 same    20    REACHABLE    1    0    same    REACHABLE    A    yes
REACHABLE S1 O0 diff    21    REACHABLE    1    0    diff    STALE    A    no
REACHABLE S1 O1 none    22    REACHABLE    1    1    none    REACHABLE    A    yes
REACHABLE S1 O1 same    23    REACHABLE    1    1    same    REACHABLE    A    yes
REACHABLE S1 O1 diff    24    REACHABLE    1    1    diff    REACHABLE    B    yes

NA Without Entry Is Ignored
    [Template]    NONE
    Send NA    addr=fe80::c25    mac=02:00:00:00:25:0a    S=1    O=1    R=1    ll=same
    Barrier    25
    Neigh Should Not Exist    fe80::c25

# A second NA claiming B must now count as "same" (case II, unchanged), not case I(a)
Stored MAC Counts As Same
    [Template]    NONE
    Start Entry    fe80::a26    02:00:00:00:26:0a    REACHABLE
    Send NA    addr=fe80::a26    mac=02:00:00:00:26:0a    S=1    O=1    ll=diff
    Send NA    addr=fe80::a26    mac=02:00:00:00:26:0a    S=0    O=0    ll=diff
    Barrier    26
    Neigh Should Be    fe80::a26    ${DIFF_MAC}    REACHABLE

Router Flag Clears
    [Template]    NONE
    Start Entry    fe80::a27    02:00:00:00:27:0a    STALE
    Send NA    addr=fe80::a27    mac=02:00:00:00:27:0a    O=1    R=1    ll=same
    Send NA    addr=fe80::a27    mac=02:00:00:00:27:0a    O=1    R=0    ll=same
    Barrier    27
    Neigh Should Be    fe80::a27    02:00:00:00:27:0a    STALE    no

# 7.1.2: hop limit must be 255
Hop Limit Not 255 Is Ignored
    [Template]    NONE
    Start Entry    fe80::a28    02:00:00:00:28:0a    STALE
    Send NA    addr=fe80::a28    mac=02:00:00:00:28:0a    S=1    O=1    R=1    ll=diff    hlim=254
    Barrier    28
    Neigh Should Be    fe80::a28    02:00:00:00:28:0a    STALE    no

# 7.1.2: S=1 to a multicast destination is invalid
Solicited NA To Multicast Is Ignored
    [Template]    NONE
    Start Entry    fe80::a29    02:00:00:00:29:0a    STALE
    Send NA    addr=fe80::a29    mac=02:00:00:00:29:0a    S=1    O=1    R=1    ll=diff    dst=ff02::1
    Barrier    29
    Neigh Should Be    fe80::a29    02:00:00:00:29:0a    STALE    no

# One entry walked through several NAs
NS Creates Stale Entry
    [Template]    NONE
    Send NS    addr=fe80::a1    mac=02:00:00:00:a1:01
    Wait Until Keyword Succeeds    2s    200ms
    ...    Neigh Should Be    addr=fe80::a1    mac=02:00:00:00:a1:01    state=STALE

NA Converts that Entry to REACHABLE
    [Template]    NONE
    Send NA    addr=fe80::a1    mac=02:00:00:00:a1:01    S=1    R=1    O=0    ll=same
    Wait Until Keyword Succeeds    2s    200ms
    ...    Neigh Should Be    addr=fe80::a1    mac=02:00:00:00:a1:01    state=REACHABLE

Now, Solicited NA with a different LL addr changes state to STALE
    [Template]    NONE
    Send NA    addr=fe80::a1    mac=02:00:00:00:a1:01    S=1    O=0    R=1    ll=diff
    Wait Until Keyword Succeeds    2s    200ms
    ...    Neigh Should Be    addr=fe80::a1    mac=02:00:00:00:a1:01    state=STALE

Solicited NA, different LL addr, Emulates a NIC swap
    [Template]    NONE
    Send NA    addr=fe80::a1    mac=02:00:00:00:99:99    S=1    O=1    R=1    ll=diff
    Wait Until Keyword Succeeds    2s    200ms
    ...    Neigh Should Be    addr=fe80::a1    mac=02:00:00:00:99:99    state=REACHABLE

*** Keywords ***
NA Row
    [Arguments]    ${id}    ${start}    ${S}    ${O}    ${ll}    ${state}    ${mac}    ${router}
    ${addr}=    Set Variable    fe80::a${id}
    ${own}=    Set Variable    02:00:00:00:${id}:0a
    Start Entry    ${addr}    ${own}    ${start}
    Send NA    addr=${addr}    mac=${own}    S=${S}    O=${O}    R=1    ll=${ll}
    Barrier    ${id}
    ${want}=    Set Variable If    '${mac}' == 'B'    ${DIFF_MAC}    ${own}
    Neigh Should Be    ${addr}    ${want}    ${state}    ${router}

# STALE: NS only. REACHABLE: then a solicited NA (R=0, so ROUTER stays "no")
Start Entry
    [Arguments]    ${addr}    ${mac}    ${start}
    Send NS    addr=${addr}    mac=${mac}
    IF    '${start}' == 'REACHABLE'
        Send NA    addr=${addr}    mac=${mac}    S=1    ll=same
    END
    Wait Until Keyword Succeeds    2s    200ms
    ...    Neigh Should Be    ${addr}    ${mac}    ${start}    no

# mctrl handles punted packets in order: once this NS's entry shows up, every NA sent
# before it was handled. Needed for "unchanged" checks, which would pass too early.
Barrier
    [Arguments]    ${id}
    Send NS    addr=fe80::b${id}    mac=02:00:00:00:${id}:0b
    Wait Until Keyword Succeeds    2s    200ms    Neigh Should Exist    fe80::b${id}

Send NS
    [Arguments]    ${addr}    ${mac}
    Run On Node    node=host1    command=python3 /nd_send.py ns src=${addr} mac=${mac}

Send NA
    [Arguments]    ${addr}    ${mac}    ${S}=0    ${R}=0    ${O}=0    ${ll}=none
    ...    ${hlim}=255    ${dst}=fe80::ff:fe00:2
    Run On Node    node=host1
    ...    command=python3 /nd_send.py na src=${addr} mac=${mac} R=${R} S=${S} O=${O} ll=${ll} hlim=${hlim} dst=${dst}

Neigh Should Be
    [Arguments]    ${addr}    ${mac}    ${state}    ${router}=\\S+
    ${out}=    Mosctl    neigh list
    # INDEX IFACE ADDRESS MAC STATE ROUTER ADJ
    Should Match Regexp    ${out}    (?m)^\\d+\\s+.+?\\s+${addr}\\s+${mac}\\s+${state}\\s+${router}\\s

Neigh Should Exist
    [Arguments]    ${addr}
    ${out}=    Mosctl    neigh list
    Should Match Regexp    ${out}    (?m)\\s${addr}\\s

Neigh Should Not Exist
    [Arguments]    ${addr}
    ${out}=    Mosctl    neigh list
    Should Not Match Regexp    ${out}    (?m)\\s${addr}\\s
