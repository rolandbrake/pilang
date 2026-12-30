import PiExpression from "./PiExpression.js";
import TokenType from "./TokenType.js";

export default class PiObjectExpression extends PiExpression {
  constructor(startToken, properties, endToken) {
    super(startToken, endToken);
    this._startToken = startToken;
    this._properties = properties; // Array of { keyToken, colonToken, value, commaToken }
    this._endToken = endToken;
  }

  format(indent = 0) {
    if (this._properties.length === 0) {
      return this.indent(indent) + this.formatComments(this._startToken, indent, "leading") +
        "{}" + this.formatComments(this._endToken, indent, "trailing");
    }

    const parts = this._properties.map(prop => prop.spread
      ? prop.spread.format(0)
      : prop.keyToken.value + (prop.colonToken ? ": " : "") + prop.value.format(0));
    const inline = "{ " + parts.join(", ") + " }";
    const tokens = [this._startToken, this._endToken, ...this._properties.flatMap(
      prop => [prop.keyToken, prop.colonToken, prop.commaToken])];
    const hasComments = tokens.some(token => token &&
      (token.leadingComments.length > 0 || token.trailingComments.length > 0));
    let result = this.indent(indent) + this.formatComments(this._startToken, indent, "leading");
    if (!hasComments && !inline.includes("\n") && indent + inline.length <= 80) {
      return result + inline + this.formatComments(this._endToken, indent, "trailing");
    }

    result += "{" + this.formatComments(this._startToken, indent, "trailing") + "\n";
    const innerIndent = indent + 2;
    const padding = this.indent(innerIndent);
    this._properties.forEach((prop, i) => {
      if (prop.keyToken) result += this.formatComments(prop.keyToken, innerIndent, "leading");
      result += padding;
      let value;
      if (prop.spread) {
        value = prop.spread.format(innerIndent);
      } else {
        result += prop.keyToken.value + this.formatComments(prop.keyToken, innerIndent, "trailing");
        if (prop.colonToken) {
          result += this.formatComments(prop.colonToken, innerIndent, "leading") + ":";
          result += this.formatComments(prop.colonToken, innerIndent, "trailing") + " ";
        }
        value = prop.value.format(innerIndent);
      }
      if (value.startsWith(padding)) value = value.slice(padding.length);
      result += value;
      if (prop.commaToken) {
        result += this.formatComments(prop.commaToken, innerIndent, "leading") + ",";
        result += this.formatComments(prop.commaToken, innerIndent, "trailing");
      } else if (i < this._properties.length - 1) {
        result += ",";
      }
      result += "\n";
    });
    return result + this.indent(indent) + this.formatComments(this._endToken, indent, "leading") +
      "}" + this.formatComments(this._endToken, indent, "trailing");
  }
  minify(context) {
    if (this._properties.length === 0) return "{}";

    const parts = this._properties.map((prop) => {
      if (prop.spread) return prop.spread.minify(context);
      const key = prop.keyToken.value;
      const expr = prop.value;
      // If key needs quotes, add them for minified output
      let minifiedKey = prop.keyToken.type === TokenType.STR || /^[a-zA-Z_][a-zA-Z0-9_]*$/.test(key) ? key : `"${key}"`;
      return minifiedKey + (prop.colonToken ? ":" : "") + expr.minify(context);
    });

    return "{" + parts.join(",") + "}";
  }
}
