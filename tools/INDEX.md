# tools/ index (read this first; paths relative to tools/)
JavaScript and shell tools around the shell. The *.js libraries are ES modules without file or process I/O; shast.js is the command line.

Task -> files:
- convert JSON <-> binary AST, print shell source: shast.js (manual: ../doc/man/shast.pod)
- binary AST reader and writer (format: ../src/tree_ser.h): ast/binary.js
- dump of a binary AST, frame by frame: shast-lib.js
- JSON, JSON5, NDJSON text: ast/json.js
- AST -> shell source: ast/printer.js
- tree statistics: ast/stats.js
- walk or rewrite a tree: ast/visitor.js
- rewrite bash syntax to POSIX: transform/herestring.js (<<<), transform/procsubst.js (<() >()), transform/append.js (+=), transform/dollarquote.js ($'...')
- SHISH_TRACE log -> process tree, event counts, Mermaid diagram: trace2seq (POSIX sh)
