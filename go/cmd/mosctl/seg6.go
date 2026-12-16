package main

import (
	"fmt"
	"strings"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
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

	cmd.AddCommand(
		seg6LocalListCmd(),
		seg6LocalGetCmd(),
		seg6LocalSetCmd("set <name>", "Create a local SID; fails if the name exists",
			(*mosclient.Client).Seg6LocalSet),
		seg6LocalSetCmd("replace <name|index>", "Replace a local SID, or create it if the name is new",
			(*mosclient.Client).Seg6LocalReplace),
		delCmd("a local SID", "<name|index>", (*mosclient.Client).Seg6LocalDel),
	)
	return cmd
}

// seg6LocalSetCmd is "set" or "replace"; both take the same flags
func seg6LocalSetCmd(use, short string,
	send func(*mosclient.Client, *mospb.Seg6Local) (uint32, error)) *cobra.Command {
	var behavior, adj string
	var vrf uint32

	set := &cobra.Command{
		Use:   use,
		Short: short,
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			b, err := pick("--behavior", seg6LocalBehaviors, behavior)
			if err != nil {
				return err
			}

			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			sid := &mospb.Seg6Local{
				Name:     k.Name,
				Index:    k.Index,
				Behavior: b,
				AdjName:  adj,
				VrfIndex: vrf,
			}

			return printIndex(send(mos(), sid))
		},
	}
	set.Flags().StringVar(&behavior, "behavior", "", "end, end.x, end.dt6 or end.dt4 (required)")
	set.Flags().StringVar(&adj, "adj", "", "adjacency, End.X only")
	set.Flags().Uint32Var(&vrf, "vrf", 0, "VRF to look up in, End.DT* only")
	set.MarkFlagRequired("behavior")

	return set
}

func seg6EncapCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "seg6-encap", Short: "SRv6 encap policies (H.Encaps, H.Encaps.Red, ...)"}

	cmd.AddCommand(
		seg6EncapListCmd(),
		seg6EncapGetCmd(),
		seg6EncapSetCmd("set <name>", "Create an encap policy; fails if the name exists",
			(*mosclient.Client).Seg6EncapSet),
		seg6EncapSetCmd("replace <name|index>", "Replace an encap policy, or create it if the name is new",
			(*mosclient.Client).Seg6EncapReplace),
		delCmd("an encap policy", "<name|index>", (*mosclient.Client).Seg6EncapDel),
	)
	return cmd
}

// seg6EncapSetCmd is "set" or "replace"; both take the same flags
func seg6EncapSetCmd(use, short string,
	send func(*mosclient.Client, *mospb.Seg6Encap) (uint32, error)) *cobra.Command {
	var behavior, src string
	var sids []string

	set := &cobra.Command{
		Use:   use,
		Short: short,
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			b, err := pick("--behavior", seg6EncapBehaviors, behavior)
			if err != nil {
				return err
			}

			srcAddr, err := parseIP6(src)
			if err != nil {
				return err
			}

			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			policy := &mospb.Seg6Encap{
				Name:     k.Name,
				Index:    k.Index,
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

			return printIndex(send(mos(), policy))
		},
	}
	set.Flags().StringVar(&behavior, "behavior", "", "h, h.red, h.l2 or h.l2.red (required)")
	set.Flags().StringVar(&src, "src", "", "outer IPv6 source address (required)")
	set.Flags().StringSliceVar(&sids, "sids", nil, "segment list, first to last, comma separated (required)")
	set.MarkFlagRequired("behavior")
	set.MarkFlagRequired("src")
	set.MarkFlagRequired("sids")

	return set
}

func seg6LocalListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List local SIDs",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_SEG6_LOCAL)
			if err != nil {
				return err
			}
			return printSeg6Locals(all.Seg6Locals, refBoth)
		},
	}
}

// mOS has no get op yet: lists every entry and keeps the match
func seg6LocalGetCmd() *cobra.Command {
	var showName bool

	get := &cobra.Command{
		Use:   "get <name|index>",
		Short: "Show one local SID",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			all, err := mos().List(mospb.ObjectType_OBJECT_SEG6_LOCAL)
			if err != nil {
				return err
			}
			for _, s := range all.Seg6Locals {
				if keyMatches(k, s.Name, s.Index) {
					return printSeg6Locals([]*mospb.Seg6Local{s}, refStyle(showName))
				}
			}
			return fmt.Errorf("no seg6-local %s", args[0])
		},
	}
	get.Flags().BoolVarP(&showName, "showname", "s", false,
		"names instead of indexes for what it points at (the index when it has no name)")
	return get
}

func printSeg6Locals(locals []*mospb.Seg6Local, ref func(name string, index uint32) string) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tNAME\tBEHAVIOR\tADJ\tVRF")
	for _, s := range locals {
		fmt.Fprintf(out, "%d\t%s\t%s\t%s\t%d\n", s.Index, formatName(s.Name), s.Behavior,
			ref(s.AdjName, s.AdjIndex), s.VrfIndex)
	}
	return out.Flush()
}

func seg6EncapListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List encap policies",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_SEG6_ENCAP)
			if err != nil {
				return err
			}
			return printSeg6Encaps(all.Seg6Encaps)
		},
	}
}

// mOS has no get op yet: lists every entry and keeps the match
func seg6EncapGetCmd() *cobra.Command {
	get := &cobra.Command{
		Use:   "get <name|index>",
		Short: "Show one encap policy",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			all, err := mos().List(mospb.ObjectType_OBJECT_SEG6_ENCAP)
			if err != nil {
				return err
			}
			for _, e := range all.Seg6Encaps {
				if keyMatches(k, e.Name, e.Index) {
					return printSeg6Encaps([]*mospb.Seg6Encap{e})
				}
			}
			return fmt.Errorf("no seg6-encap %s", args[0])
		},
	}
	return get
}

func printSeg6Encaps(encaps []*mospb.Seg6Encap) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tNAME\tBEHAVIOR\tSRC\tSIDS")
	for _, e := range encaps {
		var sids []string
		for _, sid := range e.Sids {
			sids = append(sids, formatIP6(sid))
		}
		fmt.Fprintf(out, "%d\t%s\t%s\t%s\t%s\n", e.Index, formatName(e.Name), e.Behavior,
			formatIP6(e.EncapSa), formatName(strings.Join(sids, ",")))
	}
	return out.Flush()
}
