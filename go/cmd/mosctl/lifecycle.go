package main

import (
	"github.com/saphalpdyl/mos/go/mospb"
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
		Args:  nil,
		RunE: func(cmd *cobra.Command, _ []string) error {
			_, err := send(&mospb.Request{
				Op: &mospb.Request_DcoresStart{
					DcoresStart: true,
				},
			})
			if err != nil {
				return err
			}

			return nil
		},
	}

	cmd.AddCommand(startDcore)
	return cmd
}
