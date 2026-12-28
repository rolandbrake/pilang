import PiStatement from "./PiStatement.js";

export default class PiCommaAssignmentStatement extends PiStatement {
  constructor(targets, expressions, semicolon) {
    super(targets[0].getStartToken(), semicolon || expressions.at(-1).getLastToken());
    this.targets = targets;
    this.expressions = expressions;
    this.semicolon = semicolon;
  }

  format(indent = 0) {
    return this.indent(indent) + this.targets.map(target => target.format(0).trim()).join(", ") +
      " = " + this.expressions.map(expr => expr.format(0).trim()).join(", ") +
      (this.semicolon ? ";" : "");
  }

  minify(context) {
    return this.targets.map(target => target.minify(context)).join(",") + "=" +
      this.expressions.map(expr => expr.minify(context)).join(",") + ";";
  }
}
