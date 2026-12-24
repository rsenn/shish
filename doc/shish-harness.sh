harness builtin:

- simple zero-copy fault-tolerant NDJSON tokenizer builtin
  it will do simple bracket/brace balancing with a bitmap.
  its main objective is parsing the JSON (tolerant, JSON5) string values for getting out the tool calls
  
  we'll have a builtin for this which can read a line of NDJSON or a block of JSON and which will get all strings of out it after a match criteria e.g. value size >100B or key matches a set of names and the matched values will be set as variables under a prefix, e.g. TOOLCALL_<json-pointer-to-identifier-name>
  
  
  a channel from outside the script the shell is executing.. 

  in harness mode, a setup script is started which can set the constraints and set up the hooks, which from inside the shell script aren't accessible...
  
  the harness mode can open a 2nd prompt on a socket...  it's parsing shell language too, but in this env, no builtins are available and no FS-access, no process spawning, nothing..
  
  basically only: variable assignment, function/alias defining, trap/hook defining
  
  the virtual fd/fdstable/fdstack settings can be modified...
  goal is to have all builtins using "struct fd", and the "fd" system will  be able to  be restricted (e.g. read only, only some specific directories up to some depth)

  in the harness prompt we have a builtin "monitor" .. with it we can open i/o streams of AST, TRACE or outputs...

  in the harness prompt we can pin/narrow/hook things .... and a specific function gets called on command resolution.. if that function  is defined the command search engine can be overtaken and the model facing side will see something  you got complete control over (you can implement something as shell function but make it appear as a builtin... or make builtins appear as real binaries , fake the type & hash builtins)
  
  
