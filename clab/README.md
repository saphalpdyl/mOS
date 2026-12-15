## mOS Containerlab Node

mOS packages a Containerlab (containerlab.dev) node to allow experimenting and integrating with Maeto. 

#### STEPS
```sh
# At repository root
make build-everything

cd clab
make mos-image-build
make run-example
```

From containerlab viewer (or docker CLI), open a shell on mos1
```sh
mosctl

  ▍mOS  e051210-dirty
  ▍srv6 dataplane

  address  10.0.0.2:7600
  status   ● reachable

  "help" lists commands, "exit" or Ctrl+D quits

mos> load-config /moscfg/example.moscfg
ok, index 1
ok, index 2
ok, index 1
ok, index 2
ok
ok
ok
mos>
```

### Performance
*mos-qemu clab node is meant for logical verification only.*

In a clab setup, the packets travel through veth pairs through Linux's networking stack. This mean the graph/batched-approach to mOS's packet processing is just an overhead here.

###### ALSO 
The containerlab build is built with `MOS_LOW_RES_IRQ_MODE` compiler flag, which halts the cores for 4500000 ticks when `HLT_AFTER_IDLE_COUNT=5` RX polls return empty. 

This greatly improves CPU usage while trading off performance and possible packet losses for big spikes.

![Example containerlab runnning ping between host 1 and host 2](docs/image.png)