package main

import (
	"fmt"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

var seg6LocalBehaviors = map[string]mospb.Seg6LocalBehavior{
	"end":     mospb.Seg6LocalBehavior_SEG6_LOCAL_END,
	"end.x":   mospb.Seg6LocalBehavior_SEG6_LOCAL_END_X,
	"end.dt6": mospb.Seg6LocalBehavior_SEG6_LOCAL_END_DT6,
	"end.dt4": mospb.Seg6LocalBehavior_SEG6_LOCAL_END_DT4,
}

var seg6EncapBehaviors = map[string]mospb.Seg6EncapBehavior{
	"h":        mospb.Seg6EncapBehavior_SEG6_ENCAP_H,
	"h.red":    mospb.Seg6EncapBehavior_SEG6_ENCAP_H_RED,
	"h.l2":     mospb.Seg6EncapBehavior_SEG6_ENCAP_H_L2,
	"h.l2.red": mospb.Seg6EncapBehavior_SEG6_ENCAP_H_L2_RED,
}

func seg6LocalCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "seg6-local", Short: "SRv6 local SIDs (End, End.X, End.DT6, ...)"}

	var behavior, adj string
	var vrf uint32

	set := &cobra.Command{
		Use:   "set <name>",
		Short: "Create or update a local SID",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			b, ok := seg6LocalBehaviors[behavior]
			if !ok {
				return fmt.Errorf("unknown --behavior %q (end, end.x, end.dt6, end.dt4)", behavior)
			}

			sid := &mospb.Seg6Local{
				Name:     args[0],
				Behavior: b,
				AdjName:  adj,
				VrfIndex: vrf,
			}

			reply, err := send(&mospb.Request{Op: &mospb.Request_Seg6LocalSet{Seg6LocalSet: sid}})
			if err != nil {
				return err
			}
			printIndex(reply)
			return nil
		},
	}
	set.Flags().StringVar(&behavior, "behavior", "", "end, end.x, end.dt6 or end.dt4 (required)")
	set.Flags().StringVar(&adj, "adj", "", "adjacency, End.X only")
	set.Flags().Uint32Var(&vrf, "vrf", 0, "VRF to look up in, End.DT* only")
	set.MarkFlagRequired("behavior")

	del := &cobra.Command{
		Use:   "del <name>",
		Short: "Delete a local SID",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			_, err := send(&mospb.Request{Op: &mospb.Request_Seg6LocalDel{Seg6LocalDel: args[0]}})
			if err != nil {
				return err
			}
			printOK()
			return nil
		},
	}

	cmd.AddCommand(set, del)
	return cmd
}

func seg6EncapCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "seg6-encap", Short: "SRv6 encap policies (H.Encaps, H.Encaps.Red, ...)"}

	var behavior, src string
	var sids []string

	set := &cobra.Command{
		Use:   "set <name>",
		Short: "Create or update an encap policy",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			b, ok := seg6EncapBehaviors[behavior]
			if !ok {
				return fmt.Errorf("unknown --behavior %q (h, h.red, h.l2, h.l2.red)", behavior)
			}

			srcAddr, err := parseIP6(src)
			if err != nil {
				return err
			}

			policy := &mospb.Seg6Encap{
				Name:     args[0],
				Behavior: b,
				EncapSa:  srcAddr,
			}

			for _, s := range sids {
				sid, err := parseIP6(s)
				if err != nil {
					return err
				}
				policy.Sids = append(policy.Sids, sid)
			}

			reply, err := send(&mospb.Request{Op: &mospb.Request_Seg6EncapSet{Seg6EncapSet: policy}})
			if err != nil {
				return err
			}
			printIndex(reply)
			return nil
		},
	}
	set.Flags().StringVar(&behavior, "behavior", "", "h, h.red, h.l2 or h.l2.red (required)")
	set.Flags().StringVar(&src, "src", "", "outer IPv6 source address (required)")
	set.Flags().StringSliceVar(&sids, "sids", nil, "segment list, first to last, comma separated (required)")
	set.MarkFlagRequired("behavior")
	set.MarkFlagRequired("src")
	set.MarkFlagRequired("sids")

	del := &cobra.Command{
		Use:   "del <name>",
		Short: "Delete an encap policy",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			_, err := send(&mospb.Request{Op: &mospb.Request_Seg6EncapDel{Seg6EncapDel: args[0]}})
			if err != nil {
				return err
			}
			printOK()
			return nil
		},
	}

	cmd.AddCommand(set, del)
	return cmd
}
