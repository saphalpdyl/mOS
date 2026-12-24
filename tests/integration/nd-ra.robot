*** Settings ***
Resource    clab.robot.resource
Library    String
Suite Setup    Deploy Lab
Suite Teardown    Destroy Lab

*** Test Cases ***
# RFC 4861 6.2.4. Two RAs prove the timer re-arms; no RS in the window proves
# they weren't solicited. The first RAs after boot are at most 16s apart
# (MAX_INITIAL_RTR_ADVERT_INTERVAL), so 40s covers two; stops at the second.
Unsolicited RAs Arrive Periodically
    ${out}=    Run On Node    host1    python3 /nd_sniff.py 40 2
    ${ra}=    Get Regexp Matches    ${out}    ra=(\\d+)    1
    ${rs}=    Get Regexp Matches    ${out}    rs=(\\d+)    1
    Should Be True    ${ra}[0] >= 2    msg=expected >= 2 RAs, got ${out}
    Should Be Equal As Integers    ${rs}[0]    0    msg=host1 sent an RS: ${out}
