/* transform/procsubst.js - turns "<(list)" and ">(list)" into named pipes
 *
 * procsubstToFifo(tree) returns a tree that a POSIX shell can run. No file or
 * process I/O.
 */

import { visit } from '../ast/visitor.js';

const S_PSIN = 0x200000, S_PSOUT = 0x400000;
const R_IN = 0x01, R_OUT = 0x02, R_OPEN = 0x04;
/* quoting of a string or an expansion, "${a:-b}" and "$$" */
const DQUOTED = 0x01, S_NULL = 0x2000, S_PID = 0x80, S_EXITCODE = 0x40;

const isSubst = n => n?.kind == 'command_substitution' && Number(n.flag ?? 0) & (S_PSIN | S_PSOUT);
const hex = n => `0x${n.toString(16)}`;

/* the nodes of the generated commands */
const str = (stra, flag = 0) => ({ kind: 'string', flag: hex(flag), stra });
const param = (name, flag, word = null) => ({ kind: 'parameter_expansion', flag: hex(flag), name, word });
const word = (...list) => ({ kind: 'word', list });
const simple = (args, rest) => ({ kind: 'simple_command', bgnd: 0, args, ...rest });
const command = (...argv) => simple(argv.map(a => (Array.isArray(a) ? word(...a) : word(str(a)))));
const assign = (name, ...value) => ({ kind: 'simple_command', bgnd: 0, vars: [word(str(`${name}=`), ...value)] });
const redirect = (flag, fdes, target) => ({ kind: 'redirect', flag, word: target, fdes });

/* "${TMPDIR:-/tmp}/ps.$$.N", followed by "/K" for the K-th pipe in it */
const path = (n, k) => [
  param('TMPDIR', S_NULL | DQUOTED, [word(str('/tmp'))]),
  str('/ps.', DQUOTED),
  param('$', S_PID | DQUOTED),
  str(`.${n}${k ? `/${k}` : ''}`, DQUOTED),
];

/* replaces each substitution under v by the path of a new pipe
 *
 *   any       v     a part of a command: words, assignments or redirections
 *   function  pipe  takes the substitution, returns the parts of its path
 */
function hoist(v, pipe) {
  if(Array.isArray(v)) return v.flatMap(p => (isSubst(p) ? pipe(p) : [hoist(p, pipe)]));
  if(!v || typeof v != 'object') return v;

  return Object.fromEntries(Object.entries(v).map(([k, x]) => [k, hoist(x, pipe)]));
}

/* { if mkdir && mkfifo; then list >pipe & command || status=$?; rm; fi; }
 *
 * A command that never opens a pipe leaves the list waiting to open it. "rm"
 * therefore runs with each pipe open both ways, which lets the list go on. */
function wrap(node, n, substs) {
  const status = `_ps${n}`;
  const feeders = substs.map((s, i) => {
    const output = Number(s.flag) & S_PSOUT;

    return {
      kind: 'subshell',
      cmds: s.list,
      rdir: [redirect((output ? R_IN : R_OUT) | R_OPEN, output ? 0 : 1, path(n, i + 1))],
      bgnd: 1,
    };
  });

  /* "rm -rf dir 3<>dir/1", only descriptors 3 to 9 are portable */
  if(substs.length > 7) throw new Error('too many process substitutions in one command');
  const release = substs.map((s, i) => redirect(R_IN | R_OUT | R_OPEN, 3 + i, path(n, i + 1)));

  return {
    kind: 'brace_group',
    bgnd: node.bgnd ?? 0,
    cmds: [
      {
        kind: 'if_clause',
        bgnd: 0,
        test: {
          kind: 'and',
          bgnd: 0,
          left: command('mkdir', '-m', '700', path(n)),
          right: command('mkfifo', ...substs.map((s, i) => path(n, i + 1))),
        },
        cmd0: [
          ...feeders,
          assign(status, str('0')),
          { kind: 'or', bgnd: 0, left: { ...node, bgnd: 0 }, right: assign(status, param('?', S_EXITCODE)) },
          { ...command('rm', '-rf', path(n)), rdir: release },
        ],
        cmd1: [assign(status, str('1'))],
      },
      /* the group exits as the command did */
      { kind: 'subshell', cmds: [command('exit', [param(status, DQUOTED)])] },
    ],
  };
}

function procsubstToFifo(tree) {
  let count = 0;

  /* a command takes over the substitutions of its own words; those of the
   * commands inside it are gone by the time it is visited */
  const rewrite = node => {
    const substs = [], n = count + 1;
    const pipe = s => path(n, substs.push(s));
    const own = {};

    for(const key of ['vars', 'args', 'word', 'rdir']) if(node[key]) own[key] = hoist(node[key], pipe);

    if(!substs.length) return node;
    if(node.kind == 'simple_command' && !node.args?.length && !node.rdir?.length) throw new Error('a variable cannot keep a process substitution');
    count = n;

    return wrap({ ...node, ...own }, n, substs);
  };

  const kinds = ['simple_command', 'brace_group', 'subshell', 'if_clause', 'for_clause', 'while_clause', 'until_clause', 'case_clause'];
  const result = visit(tree, Object.fromEntries(kinds.map(k => [k, rewrite])));

  visit(result, {
    command_substitution(s) {
      if(isSubst(s)) throw new Error('cannot rewrite a process substitution in this place');

      return s;
    },
  });

  return result;
}

export { procsubstToFifo };
