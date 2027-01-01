## moxy-virtio

PMD for VIRTIO Version 1.2 with packed rings and modern-only interface.

#### PROBLEMS WITH UK VIRTIO-NET

`uknetdev.c` the "PMD" on top of uk's virtio-net was performed horribly for high-performance polling scenarios (0.8
Mpps). It allowed on packet per call-- each with full overhead of fences, doorbells etc.

Furthermore, the tx queue was
capped to 1. CPU port (which is what virtio link was
intended for) required >= 1 tx queues.