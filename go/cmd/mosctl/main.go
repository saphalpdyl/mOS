// mosctl configures a running mOS through mctrl's control socket.
package main

import (
	"fmt"
	"os"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
)

var addr string

func main() {
	root := &cobra.Command{
		Use:          "mosctl",
		Short:        "Configure a running mOS",
		SilenceUsage: true,
	}
	root.PersistentFlags().StringVar(&addr, "addr", "10.0.0.2:7600", "mctrl address")

	root.AddCommand(ifaceCmd())
	root.AddCommand(adjCmd())
	root.AddCommand(lkoCmd())
	root.AddCommand(routeCmd())
	root.AddCommand(seg6LocalCmd())
	root.AddCommand(seg6EncapCmd())
	root.AddCommand(listCmd())

	if err := root.Execute(); err != nil {
		os.Exit(1)
	}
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
