# moxy-82599: Intel 82599 (X520-DA2) driver

Poll mode driver (PMD) for the Intel 82599 10 GbE controller (as on the X520-DA2), for mOS. Part of the moxy driver
family; backend name `moxy-82599`.

Datasheet reference: Intel 82599 10 GbE Controller Datasheet Revision 3.5

### Performance

On RX-only benchmark with mOS on 281K routes from 65K prefixes on an unpinned vCPU, the path w/ moxy-82599 ran at
**14.5 Mpps**.

With RX-TX full path with the same environment, it runs at **10.8 Mpps** with 0.85 - 1% loss. Not great, but good enough
for the first try.
