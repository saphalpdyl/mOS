package main

import (
	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

var ifaceTypes = map[string]mospb.InterfaceType{
	"port": mospb.InterfaceType_INTERFACE_TYPE_PORT,
	"sub":  mospb.InterfaceType_INTERFACE_TYPE_SUB,
	"tun":  mospb.InterfaceType_INTERFACE_TYPE_TUN,
	"lo":   mospb.InterfaceType_INTERFACE_TYPE_LO,
}

func ifaceCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "iface", Short: "Interfaces"}

	var typ, mac, backend, backendArgs string
	var mtu uint32
	var addrs []string

	set := &cobra.Command{
		Use:   "set <name>",
		Short: "Create or update an interface",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			ifaceType, err := pick("--type", ifaceTypes, typ)
			if err != nil {
				return err
			}

			iface := &mospb.Interface{
				Name:        args[0],
				Type:        ifaceType,
				Mtu:         mtu,
				Backend:     backend,
				BackendArgs: backendArgs,
			}

			if mac != "" {
				hw, err := parseMAC(mac)
				if err != nil {
					return err
				}
				iface.Mac = hw
			}

			for _, a := range addrs {
				prefix, err := parsePrefix(a)
				if err != nil {
					return err
				}
				iface.Addrs = append(iface.Addrs, prefix)
			}

			return sendIndex(&mospb.Request{Op: &mospb.Request_IfaceSet{IfaceSet: iface}})
		},
	}
	set.Flags().StringVar(&typ, "type", "port", "port, sub, tun or lo")
	set.Flags().Uint32Var(&mtu, "mtu", 0, "MTU, 0 keeps the device's")
	set.Flags().StringVar(&mac, "mac", "", "MAC, empty keeps the device's")
	set.Flags().StringArrayVar(&addrs, "addr", nil, "IPv6 address/prefix, repeat for more")
	set.Flags().StringVar(&backend, "backend", "", "port backend, e.g. uknetdev")
	set.Flags().StringVar(&backendArgs, "backend-args", "", "backend arguments, e.g. dev=0")

	cmd.AddCommand(set, delCmd("an interface", func(name string) *mospb.Request {
		return &mospb.Request{Op: &mospb.Request_IfaceDel{IfaceDel: name}}
	}))
	return cmd
}
