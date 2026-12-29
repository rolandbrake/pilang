import PiExpression from "./PiExpression.js";

export default class PiComprehensionExpression extends PiExpression {
  constructor(start, result, iterators, conditions, end) {
    super(start, end);
    this.result = result;
    this.iterators = iterators;
    this.conditions = conditions;
  }

  format(indent = 0) {
    const iterators = this.iterators.map(item => `${item.name.value} in ${item.iterable.format(0)}`).join(", ");
    const conditions = this.conditions.map(item => item.format(0)).join(", ");
    return this.indent(indent) + "[" + this.result.format(0) + " : " + iterators +
      (conditions ? " : " + conditions : "") + "]";
  }

  minify(context) {
    context.pushScope();
    const iterators = this.iterators.map(item => `${context.setValue(item.name.value)} in ${item.iterable.minify(context)}`).join(",");
    const conditions = this.conditions.map(item => item.minify(context)).join(",");
    const result = "[" + this.result.minify(context) + ":" + iterators + (conditions ? ":" + conditions : "") + "]";
    context.popScope();
    return result;
  }
}
