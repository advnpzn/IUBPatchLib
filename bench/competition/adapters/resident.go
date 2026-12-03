package main

import (
	"bufio"
	"bytes"
	"fmt"
	rp "github.com/olsonb97/RomPatcher.go"
	"os"
	"time"
)

func read(path string) []byte {
	data, err := os.ReadFile(path)
	if err != nil {
		panic(err)
	}
	return data
}

func main() {
	source, patch, expected := read(os.Args[1]), read(os.Args[2]), read(os.Args[3])
	options := rp.ApplyOptions{Validate: true}
	var cached rp.Patch
	scan := bufio.NewScanner(os.Stdin)
	if len(os.Args) == 5 {
		var err error
		cached, err = rp.Parse(patch)
		if err != nil {
			for scan.Scan() {
				fmt.Println("reject")
			}
			return
		}
	}
	for scan.Scan() {
		begin := time.Now()
		var output []byte
		var err error
		if cached == nil {
			output, err = rp.Apply(source, patch, options)
		} else {
			output, err = rp.ApplyParsedWithOptions(source, cached, options)
		}
		elapsed := time.Since(begin)
		if err != nil {
			fmt.Println("reject")
		} else if !bytes.Equal(expected, output) {
			fmt.Println("wrong")
		} else {
			fmt.Println(elapsed.Nanoseconds())
		}
	}
}
