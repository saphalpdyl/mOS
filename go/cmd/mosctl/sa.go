package main

import (
	"encoding/hex"
	"fmt"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
)

func saCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "sa", Aliases: []string{"sas"}, Short: "IPsec SAs"}
	cmd.AddCommand(saListCmd(), saAddCmd())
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

func saAddCmd() *cobra.Command {
	var key, salt string

	add := &cobra.Command{
		Use:   "add <name>",
		Short: "Install an inbound AES-128-GCM SA; mOS picks the SPI and prints it",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			k, err := parseHexN(key, 16, "--key")
			if err != nil {
				return err
			}
			s, err := parseHexN(salt, 4, "--salt")
			if err != nil {
				return err
			}

			index, err := mos().IpsecSAAdd(&mospb.IpsecSaAdd{Name: args[0], Key: k, Salt: s})
			if err != nil {
				return err
			}
			fmt.Printf("ok, index %d, spi 0x%08x\n", index, mosclient.IpsecSPIBase+index)
			return nil
		},
	}
	add.Flags().StringVar(&key, "key", "", "AES-128 key, 32 hex digits (required)")
	add.Flags().StringVar(&salt, "salt", "", "salt, 8 hex digits (required)")
	add.MarkFlagRequired("key")
	add.MarkFlagRequired("salt")

	return add
}

// parseHexN decodes exactly n bytes of hex
func parseHexN(s string, n int, flag string) ([]byte, error) {
	b, err := hex.DecodeString(s)
	if err != nil || len(b) != n {
		return nil, fmt.Errorf("%s must be %d hex digits", flag, 2*n)
	}
	return b, nil
}

func printSAs(sas []*mospb.IpsecSa) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tNAME\tSPI\tSEQ\tREPLAY")
	for _, sa := range sas {
		fmt.Fprintf(out, "%d\t%s\t0x%08x\t%d\t%d\n", sa.Index, sa.Name, sa.Spi, sa.SeqNumber,
			sa.AntiReplayWindow)
	}
	return out.Flush()
}
