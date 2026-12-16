package main

import (
	"fmt"
	"net/netip"
	"strconv"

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

			return printOK(mos().RouteAdd(route))
		},
	}
	add.Flags().StringVar(&lko, "lko", "", "lookup object the route points at (required)")
	add.Flags().Uint32Var(&fib, "fib", 0, "FIB (VRF) index")
	add.MarkFlagRequired("lko")

	load := &cobra.Command{
		Use:   "load <path>",
		Short: "Add every route in a file, one \"<prefix> <lko> <fib>\" per line",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			path := parsePath(args[0])

			routes := []*mospb.Route{}
			lines := []int{} // file line of each route, for errors
			err := eachLine(path, func(line int, vals []string) error {
				if len(vals) != 3 {
					return fmt.Errorf("want <prefix> <lko> <fib>, got %d columns", len(vals))
				}

				prefix, err := parsePrefix(vals[0])
				if err != nil {
					return err
				}

				fib, err := strconv.ParseUint(vals[2], 10, 32)
				if err != nil {
					return err
				}

				routes = append(routes, &mospb.Route{
					FibIndex: uint32(fib),
					Prefix:   prefix,
					LkoName:  vals[1],
				})
				lines = append(lines, line)
				return nil
			})
			if err != nil {
				return err
			}

			sent, err := mos().RouteAddBatch(routes)
			if err != nil {
				return fmt.Errorf("%s:%d: %w", path, lines[sent], err)
			}

			fmt.Printf("ok, %d routes\n", sent)
			return nil
		},
	}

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

			return printOK(mos().RouteDel(route))
		},
	}
	del.Flags().Uint32Var(&delFib, "fib", 0, "FIB (VRF) index")

	cmd.AddCommand(routeListCmd(), routeGetCmd(), routeShowCmd(), add, del, load)
	return cmd
}

func routeListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List routes",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_ROUTE)
			if err != nil {
				return err
			}
			return printRoutes(all.Routes, refBoth)
		},
	}
}

// mOS has no get op yet: lists every route and keeps the ones with this prefix, in any FIB
func routeGetCmd() *cobra.Command {
	var showName bool

	get := &cobra.Command{
		Use:   "get <prefix>",
		Short: "Show the route for one prefix",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			prefix, err := parsePrefix(args[0])
			if err != nil {
				return err
			}
			want := formatPrefix(prefix)

			all, err := mos().List(mospb.ObjectType_OBJECT_ROUTE)
			if err != nil {
				return err
			}

			var found []*mospb.Route
			for _, r := range all.Routes {
				if formatPrefix(r.Prefix) == want {
					found = append(found, r)
				}
			}
			if len(found) == 0 {
				return fmt.Errorf("no route for %s", want)
			}
			return printRoutes(found, refStyle(showName))
		},
	}
	get.Flags().BoolVarP(&showName, "showname", "s", false,
		"names instead of indexes for what it points at (the index when it has no name)")
	return get
}

// show is a lookup, not a key: the route a packet to this address takes
func routeShowCmd() *cobra.Command {
	var fib uint32
	var showName bool

	show := &cobra.Command{
		Use:   "show <address>",
		Short: "Show the route a packet to this address takes (longest prefix match)",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			addr, err := netip.ParseAddr(args[0])
			if err != nil {
				return err
			}
			if !addr.Is6() || addr.Is4In6() {
				return fmt.Errorf("%q is not an IPv6 address", args[0])
			}

			bytes := addr.As16()
			route, err := mos().RouteShow(&mospb.Route{
				FibIndex: fib,
				Prefix:   &mospb.Ip6Prefix{Addr: bytes[:], Len: 128},
			})
			if err != nil {
				return err
			}
			return printRoutes([]*mospb.Route{route}, refStyle(showName))
		},
	}
	show.Flags().Uint32Var(&fib, "fib", 0, "FIB (VRF) index")
	show.Flags().BoolVarP(&showName, "showname", "s", false,
		"names instead of indexes for what it points at (the index when it has no name)")
	return show
}

func printRoutes(routes []*mospb.Route, ref func(name string, index uint32) string) error {
	out := newTable()
	fmt.Fprintln(out, "FIB\tPREFIX\tLKO")
	for _, r := range routes {
		fmt.Fprintf(out, "%d\t%s\t%s\n", r.FibIndex, formatPrefix(r.Prefix), ref(r.LkoName, r.LkoIndex))
	}
	return out.Flush()
}
