package main

import (
	"fmt"
	"os/signal"
	"syscall"
	"time"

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

			res, err := mos().Ping(da, -1) // -1 session ID means new session
			if err != nil {
				return err
			}

			sessionID := res.Id

			err, shouldReturn := doPing(cmd, sessionID, da)
			if shouldReturn || err != nil {
				return err
			}

			fmt.Println("Done..")
			return nil
		},
	}
}

func doPing(cmd *cobra.Command, sessionID uint32, da []byte) (error, bool) {
	ctx, stop := signal.NotifyContext(cmd.Context(), syscall.SIGINT, syscall.SIGTERM)
	defer stop()

	ticker := time.NewTicker(1 * time.Second)
	defer ticker.Stop()

	pollerTicker := time.NewTicker(100 * time.Millisecond)
	defer pollerTicker.Stop()

	seq := 1

	// The first ping was sent by the caller; poll until it's answered, ping again every second
	gotReply := false
	for {
		select {
		case <-ctx.Done():
			return nil, true
		case <-pollerTicker.C:
			if gotReply {
				continue
			}
			pollReply, err := mos().PingPoll(sessionID)
			if err != nil {
				return err, true
			}
			if pollReply.Done > 0 {
				fmt.Printf("Ping to %s seq=%d RTT=%d ns, %.3fms \n", formatIP6(da), seq, pollReply.RttNs, float64(pollReply.RttNs)/1e6)
				gotReply = true
			}
		case <-ticker.C:
			if !gotReply {
				fmt.Printf("Ping to %s timed out\n", formatIP6(da))
			}
			if _, err := mos().Ping(da, int32(sessionID)); err != nil {
				return err, true
			}
			seq++
			gotReply = false
		}
	}
}
