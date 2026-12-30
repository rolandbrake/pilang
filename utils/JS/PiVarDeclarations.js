import PiStatement from "./PiStatement.js";
import PiFuncDeclExpression from "./PiFuncDeclExpression.js";

export default class PiVarDeclarations extends PiStatement {
  constructor(declarationToken, declarations, semicolonToken = null) {
    const lastToken =
      semicolonToken || declarations[declarations.length - 1].getLastToken();
    super(declarationToken, lastToken);
    this._declarationToken = declarationToken;
    this._declarations = declarations;
    this._semicolon = semicolonToken;
  }

  format(indent = 0) {
    let result = "";
    const leadingComments = this.formatComments(this._declarationToken, indent, "leading");
    if (leadingComments.length > 0) {
      result += leadingComments;
    }
    if (result.length === 0 || result.endsWith('\n')) {
      result += this.indent(indent);
    }

    result += this._declarationToken.value;
    result += this.formatComments(this._declarationToken, indent, "trailing");
    result += " ";

    const declStrings = this._declarations.map((decl) => decl.format(indent));
    const joined = declStrings.join(", ");
    const multiline = indent + result.length + joined.length > 80 || joined.includes("\n");
    result += declStrings.join(multiline ? ",\n" + this.indent(indent + 2) : ", ");

    if (this._semicolon) {
      result += this.formatComments(this._semicolon, indent, "leading");
      result += ";";
      result += this.formatComments(this._semicolon, indent, "trailing");
    }

    return result;
  }

  minify(context) {
    let s = this._declarationToken.value + " ";
    for (let i = 0; i < this._declarations.length; i++) {
      const d = this._declarations[i];
      const name = d.getName();

      const init = d.getInit();
      let mangled;
      let value = "";
      if (init instanceof PiFuncDeclExpression) {
        mangled = context.setValue(name);
        value = init.minify(context);
      } else {
        if (init) value = init.minify(context);
        mangled = context.setValue(name);
      }
      s += mangled;
      if (init) s += "=" + value;
      s += i < this._declarations.length - 1 ? "," : "";
    }

    s += ";";
    return s;
  }
}
