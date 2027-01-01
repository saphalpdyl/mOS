# moxy-82599

Poll mode driver (PMD) for the Intel 82599 10 GbE controller (as on the X520-DA2), for mOS. Part of the moxy driver
family; backend name `moxy-82599`.

Datasheet reference: Intel 82599 10 GbE Controller Datasheet Revision 3.5

### Performance

Runs at near-line rate (~14.53) on IPv6 DFZ-scale table. Benchmarked on single pinned core on Ryzen 9 7950X without a
cap on the clock rate.