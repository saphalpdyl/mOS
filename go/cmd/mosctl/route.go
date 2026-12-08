package main

import (
	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

func routeCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "route", Short: "IPv6 routes"}

	var lko string
	var fib uint32

	add := &cobra.Command{
		Use:   "add <prefix>",
		Short: "Add or replace a route",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			prefix, err := parsePrefix(args[0])
			if err != nil {
				return err
			}

			route := &mospb.Route{
				FibIndex: fib,
				Prefix:   prefix,
				LkoName:  lko,
			}

			_, err = send(&mospb.Request{Op: &mospb.Request_RouteAdd{RouteAdd: route}})
			if err != nil {
				return err
			}
			printOK()
			return nil
		},
	}
	add.Flags().StringVar(&lko, "lko", "", "lookup object the route points at (required)")
	add.Flags().Uint32Var(&fib, "fib", 0, "FIB (VRF) index")
	add.MarkFlagRequired("lko")

	var delFib uint32

	del := &cobra.Command{
		Use:   "del <prefix>",
		Short: "Delete a route",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			prefix, err := parsePrefix(args[0])
			if err != nil {
				return err
			}

			route := &mospb.Route{
				FibIndex: delFib,
				Prefix:   prefix,
			}

			_, err = send(&mospb.Request{Op: &mospb.Request_RouteDel{RouteDel: route}})
			if err != nil {
				return err
			}
			printOK()
			return nil
		},
	}
	del.Flags().Uint32Var(&delFib, "fib", 0, "FIB (VRF) index")

	cmd.AddCommand(add, del)
	return cmd
}
