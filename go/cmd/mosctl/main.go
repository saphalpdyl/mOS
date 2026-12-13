// mosctl configures a running mOS through mctrl's control socket.
package main

import (
	"fmt"
	"os"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
)

const defaultAddr = "10.0.0.2:7600"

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
	root.AddCommand(listCmd())
	root.AddCommand(showCmd())
	root.AddCommand(lifecycleCmd())

	return root
}

// send opens a connection, sends one request and closes the connection
func send(req *mospb.Request) (*mospb.Reply, error) {
	client, err := mosclient.Dial(addr)
	if err != nil {
		return nil, err
	}
	defer client.Close()

	return client.Do(req)
}

func printIndex(reply *mospb.Reply) {
	fmt.Printf("ok, index %d\n", reply.Index)
}

func printOK() {
	fmt.Println("ok")
}
