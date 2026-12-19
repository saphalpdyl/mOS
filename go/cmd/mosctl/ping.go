package main

import (
	"fmt"

	"github.com/spf13/cobra"
)

func pingCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "ping <ipv6 addr>",
		Short: "Send one ICMPv6 Echo Request from mOS",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			da, err := parseIP6(args[0])
			if err != nil {
				return err
			}

			res, err := mos().Ping(da)
			if err != nil {
				return err
			}

			fmt.Printf("echo request to %s, id %d\n", formatIP6(da), res.GetId())
			return nil
		},
	}
}
