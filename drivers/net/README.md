## Network Drivers

mOS has a custom `moxy` family of poll mode drivers. Currently, there are two:

- `moxy-82599`: PMD for Intel X520-DA2; originally called moxy.
- `moxy-virtio`: PMD for virtio. Unikraft's virtio-net is interrupt-oriented. 