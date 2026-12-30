// mosctl configures a running mOS through mctrl's control socket.
package main

import (
	"os"

	"github.com/spf13/cobra"
)

const defaultAddr = "10.99.0.2:7600"

// mctrl address of the command that is running; set by the --addr flag
var addr string

func main() {
	root := newRootCmd(defaultAddr, false)
	if err := root.Execute(); err != nil {
		os.Exit(1)
	}
}

// newRootCmd builds the whole command tree. The shell builds a fresh one for every line,
// so flag values from one line never carry over to the next.
func newRootCmd(startAddr string, inShell bool) *cobra.Command {
	root := &cobra.Command{
		Use:          "mosctl",
		Short:        "Configure a running mOS (no command: interactive shell)",
		Args:         cobra.NoArgs,
		SilenceUsage: true,
	}
	root.PersistentFlags().StringVar(&addr, "addr", startAddr, "mctrl address")

	if !inShell {
		root.RunE = func(cmd *cobra.Command, args []string) error {
			return runShell(addr)
		}
	}

	root.AddCommand(ifaceCmd())
	root.AddCommand(adjCmd())
	root.AddCommand(lkoCmd())
	root.AddCommand(routeCmd())
	root.AddCommand(seg6LocalCmd())
	root.AddCommand(seg6EncapCmd())
	root.AddCommand(neighCmd())
	root.AddCommand(saCmd())
	root.AddCommand(lifecycleCmd())
	root.AddCommand(pingCmd())
	root.AddCommand(loadConfigCmd())

	return root
}
