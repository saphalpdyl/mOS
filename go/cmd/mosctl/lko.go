package main

import (
	"fmt"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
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

	cmd.AddCommand(
		lkoListCmd(),
		lkoGetCmd(),
		lkoSetCmd("set <name>", "Create a lookup object; fails if the name exists", (*mosclient.Client).LkoSet),
		lkoSetCmd("replace <name|index>", "Replace a lookup object, or create it if the name is new",
			(*mosclient.Client).LkoReplace),
		delCmd("a lookup object", "<name|index>", (*mosclient.Client).LkoDel),
	)
	return cmd
}

// lkoSetCmd is "set" or "replace"; both take the same flags
func lkoSetCmd(use, short string, send func(*mosclient.Client, *mospb.Lko) (uint32, error)) *cobra.Command {
	var typ, target string

	set := &cobra.Command{
		Use:   use,
		Short: short,
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			lkoType, err := pick("--type", lkoTypes, typ)
			if err != nil {
				return err
			}

			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			lko := &mospb.Lko{
				Name:       k.Name,
				Index:      k.Index,
				Type:       lkoType,
				TargetName: target,
			}

			return printIndex(send(mos(), lko))
		},
	}
	set.Flags().StringVar(&typ, "type", "", "drop, adj, localsid, lb, glean, local, sr-policy or localsid-decap (required)")
	set.Flags().StringVar(&target, "target", "", "name of the adj, seg6-local or seg6-encap it points at")
	set.MarkFlagRequired("type")

	return set
}

func lkoListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List lookup objects",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_LKO)
			if err != nil {
				return err
			}
			return printLkos(all.Lkos, refBoth)
		},
	}
}

// mOS has no get op yet: lists every entry and keeps the match
func lkoGetCmd() *cobra.Command {
	var showName bool

	get := &cobra.Command{
		Use:   "get <name|index>",
		Short: "Show one lookup object",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			all, err := mos().List(mospb.ObjectType_OBJECT_LKO)
			if err != nil {
				return err
			}
			for _, l := range all.Lkos {
				if keyMatches(k, l.Name, l.Index) {
					return printLkos([]*mospb.Lko{l}, refStyle(showName))
				}
			}
			return fmt.Errorf("no lko %s", args[0])
		},
	}
	get.Flags().BoolVarP(&showName, "showname", "s", false,
		"names instead of indexes for what it points at (the index when it has no name)")
	return get
}

func printLkos(lkos []*mospb.Lko, ref func(name string, index uint32) string) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tNAME\tTYPE\tTARGET")
	for _, l := range lkos {
		fmt.Fprintf(out, "%d\t%s\t%s\t%s\n", l.Index, formatName(l.Name), l.Type,
			ref(l.TargetName, l.TargetIndex))
	}
	return out.Flush()
}
