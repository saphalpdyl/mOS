# IXGBE driver for Intel X520-DA2

Poll mode driver (PMD) for Intel X520-DA2 for mOS.

Datasheet reference: Intel 82599 10 GbE Controller Datasheet Revision 3.5

### Performance

On RX-only benchmark with mOS on 281K routes from 65K prefixes on an unpinned vCPU, the path w/ moxy ran at **14.5
Mpps**.

With RX-TX full path with the same environment, it runs at **10.8 Mpps** with 0.85 - 1% loss. Not great, but good enough
for the first try.