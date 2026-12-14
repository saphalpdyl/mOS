package main

import (
	"fmt"
	"strconv"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
)

// mos.route_batch.routes max_count in proto/mos.options
const routeBatchMax = 256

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

			return sendOK(&mospb.Request{Op: &mospb.Request_RouteAdd{RouteAdd: route}})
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

			client, err := mosclient.Dial(addr)
			if err != nil {
				return err
			}
			defer client.Close()

			var sent uint32 = 0
			for cur := 0; cur < len(routes); cur += routeBatchMax {
				rangeEnd := min(cur+routeBatchMax, len(routes))

				routesToSend := routes[cur:rangeEnd]
				request := &mospb.Request{
					Op: &mospb.Request_RouteBatch{
						RouteBatch: &mospb.RouteBatch{
							Routes: routesToSend,
						},
					},
				}

				reply, err := client.Do(request)
				if err != nil {
					// GetCount is 0 on a nil reply, which points at the batch's first route
					return fmt.Errorf("%s:%d: %w", path, lines[cur+int(reply.GetCount())], err)
				}

				sent += uint32(reply.GetCount())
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

			return sendOK(&mospb.Request{Op: &mospb.Request_RouteDel{RouteDel: route}})
		},
	}
	del.Flags().Uint32Var(&delFib, "fib", 0, "FIB (VRF) index")

	cmd.AddCommand(add, del, load)
	return cmd
}
