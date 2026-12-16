package main

import (
	"fmt"
	"os"
	"text/tabwriter"

	"github.com/spf13/cobra"
)

func lifecycleCmd() *cobra.Command {
	cmd := &cobra.Command{
		Use:   "lc",
		Short: "Router lifecycle (core start, status, errors etc. )",
	}

	startDcore := &cobra.Command{
		Use:   "start",
		Short: "Starts dataplane cores (d-cores)",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, _ []string) error {
			return printOK(mos().DcoresStart())
		},
	}

	showCores := &cobra.Command{
		Use:   "show-cores",
		Short: "Dataplane cores and their loop counters",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, _ []string) error {
			dcores, err := mos().DcoresGetRuntime()
			if err != nil {
				return err
			}

			out := tabwriter.NewWriter(os.Stdout, 0, 4, 2, ' ', 0)
			fmt.Fprintln(out, "CPU\tSTATE\tITERATIONS")
			for _, d := range dcores {
				state := "running"
				if d.Offline {
					state = "offline"
				}
				fmt.Fprintf(out, "%d\t%s\t%d\n", d.Cpu, state, d.LoopCounter)
			}
			return out.Flush()
		},
	}

	cmd.AddCommand(startDcore, showCores)
	return cmd
}
