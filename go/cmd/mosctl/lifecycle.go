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

	showEl := &cobra.Command{
		Use:   "el",
		Short: "Control core event loop: pending timers and queued events",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, _ []string) error {
			el, err := mos().ElGetState()
			if err != nil {
				return err
			}

			fmt.Printf("timers %d, queued %d, processed %d\n", el.NTimers, el.NQueued, el.NProcessed)
			out := tabwriter.NewWriter(os.Stdout, 0, 4, 2, ' ', 0)
			fmt.Fprintln(out, "NAME\tKIND\tDUE")
			for _, e := range el.Events {
				name, kind, due := e.Name, "timer", fmt.Sprintf("%dms", e.DueInMs)
				if name == "" {
					name = "-"
				}
				if e.Queued {
					kind, due = "queued", "-"
				}
				fmt.Fprintf(out, "%s\t%s\t%s\n", name, kind, due)
			}
			return out.Flush()
		},
	}

	cmd.AddCommand(startDcore, showCores, showEl)
	return cmd
}
