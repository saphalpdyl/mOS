package main

import (
	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

var lkoTypes = map[string]mospb.LkoType{
	"drop":           mospb.LkoType_LKO_DROP,
	"adj":            mospb.LkoType_LKO_ADJ,
	"localsid":       mospb.LkoType_LKO_LOCALSID,
	"lb":             mospb.LkoType_LKO_LB,
	"glean":          mospb.LkoType_LKO_GLEAN,
	"local":          mospb.LkoType_LKO_LOCAL,
	"sr-policy":      mospb.LkoType_LKO_SR_POLICY,
	"localsid-decap": mospb.LkoType_LKO_LOCALSID_DECAP,
}

func lkoCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "lko", Short: "Lookup objects (what a route points at)"}

	var typ, target string

	set := &cobra.Command{
		Use:   "set <name>",
		Short: "Create or update a lookup object",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			lkoType, err := pick("--type", lkoTypes, typ)
			if err != nil {
				return err
			}

			lko := &mospb.Lko{
				Name:       args[0],
				Type:       lkoType,
				TargetName: target,
			}

			return sendIndex(&mospb.Request{Op: &mospb.Request_LkoSet{LkoSet: lko}})
		},
	}
	set.Flags().StringVar(&typ, "type", "", "drop, adj, localsid, lb, glean, local, sr-policy or localsid-decap (required)")
	set.Flags().StringVar(&target, "target", "", "name of the adj, seg6-local or seg6-encap it points at")
	set.MarkFlagRequired("type")

	cmd.AddCommand(set, delCmd("a lookup object", func(name string) *mospb.Request {
		return &mospb.Request{Op: &mospb.Request_LkoDel{LkoDel: name}}
	}))
	return cmd
}
