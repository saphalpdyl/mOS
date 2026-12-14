package main

import (
	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

const etherTypeIPv6 = 0x86dd

func adjCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "adj", Short: "Adjacencies (next hops)"}

	var iface, mac string

	set := &cobra.Command{
		Use:   "set <name>",
		Short: "Create or update an adjacency",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			adj := &mospb.Adj{
				Name:      args[0],
				IfaceName: iface,
				EtherType: etherTypeIPv6,
			}

			if mac != "" {
				hw, err := parseMAC(mac)
				if err != nil {
					return err
				}
				adj.IsStaticDa = true
				adj.FarDa = hw
			}

			return sendIndex(&mospb.Request{Op: &mospb.Request_AdjSet{AdjSet: adj}})
		},
	}
	set.Flags().StringVar(&iface, "iface", "", "interface to send out of (required)")
	set.Flags().StringVar(&mac, "mac", "", "next hop's MAC, leave out if not known")
	set.MarkFlagRequired("iface")

	cmd.AddCommand(set, delCmd("an adjacency", func(name string) *mospb.Request {
		return &mospb.Request{Op: &mospb.Request_AdjDel{AdjDel: name}}
	}))
	return cmd
}
