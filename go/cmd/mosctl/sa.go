package main

import (
	"fmt"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

func saCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "sa", Aliases: []string{"sas"}, Short: "IPsec SAs (read-only)"}
	cmd.AddCommand(saListCmd())
	return cmd
}

func saListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List installed SAs (keys are never shown)",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_IPSEC_SA)
			if err != nil {
				return err
			}
			return printSAs(all.IpsecSAs)
		},
	}
}

func printSAs(sas []*mospb.IpsecSa) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tSPI\tSEQ\tREPLAY")
	for _, sa := range sas {
		fmt.Fprintf(out, "%d\t0x%08x\t%d\t%d\n", sa.Index, sa.Spi, sa.SeqNumber, sa.AntiReplayWindow)
	}
	return out.Flush()
}
