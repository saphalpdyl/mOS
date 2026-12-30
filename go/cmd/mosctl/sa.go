package main

import (
	"encoding/hex"
	"fmt"
	"strconv"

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
	var key, salt, spi string
	var out bool

	add := &cobra.Command{
		Use:   "add <name>",
		Short: "Install an AES-128-GCM SA; inbound SPIs are picked by mOS, outbound ones by the peer",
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

			req := &mospb.IpsecSaAdd{Name: args[0], Key: k, Salt: s, Outbound: out}
			if out {
				v, err := strconv.ParseUint(spi, 0, 32)
				if err != nil || v < mosclient.IpsecSPIBase {
					return fmt.Errorf("--spi must be the peer's SPI, %d or more", mosclient.IpsecSPIBase)
				}
				req.Spi = uint32(v)
			} else if spi != "" {
				return fmt.Errorf("--spi is only for --out; mOS picks inbound SPIs")
			}

			index, err := mos().IpsecSAAdd(req)
			if err != nil {
				return err
			}
			if !out {
				req.Spi = mosclient.IpsecSPIBase + index
			}
			fmt.Printf("ok, index %d, spi 0x%08x\n", index, req.Spi)
			return nil
		},
	}
	add.Flags().StringVar(&key, "key", "", "AES-128 key, 32 hex digits (required)")
	add.Flags().StringVar(&salt, "salt", "", "salt, 8 hex digits (required)")
	add.Flags().BoolVar(&out, "out", false, "outbound SA (needs --spi)")
	add.Flags().StringVar(&spi, "spi", "", "outbound only: the SPI the peer picked, e.g. 0x1000")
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
	fmt.Fprintln(out, "INDEX\tNAME\tDIR\tSPI\tTUN\tSEQ\tREPLAY")
	for _, sa := range sas {
		dir := "in"
		if sa.Outbound {
			dir = "out"
		}
		tun := sa.TunName
		if tun == "" {
			tun = "-"
		}
		fmt.Fprintf(out, "%d\t%s\t%s\t0x%08x\t%s\t%d\t%d\n", sa.Index, sa.Name, dir, sa.Spi, tun,
			sa.SeqNumber, sa.AntiReplayWindow)
	}
	return out.Flush()
}
