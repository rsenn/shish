/* ast/visitor.js - visitor pattern over the JSON syntax tree
 *
 * visit(tree, visitor) returns a new tree. No file or process I/O.
 */

/* walks the tree bottom-up and calls visitor[kind](node) on each node, whose
 * children have been visited already.
 *
 *   object  tree     a node, a list of nodes, or a leaf value
 *   object  visitor  methods named by node kind; each returns the node that
 *                    takes the place of its argument
 */
function visit(tree, visitor) {
  if(Array.isArray(tree)) return tree.map(n => visit(n, visitor));
  if(!tree || typeof tree != 'object') return tree;

  const node = Object.fromEntries(Object.entries(tree).map(([k, v]) => [k, visit(v, visitor)]));

  return Object.hasOwn(visitor, node.kind) ? visitor[node.kind](node) : node;
}

export { visit };
