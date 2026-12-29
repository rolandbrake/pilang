export default class PiMangler {
  constructor(reserved = []) {
    this.counter = 0;
    this.map = new Map(); // original -> minified
    this.reverse = new Map(); // minified -> original
    this.reserved = new Set([...reserved, ..."if in is or and not for fun let var nil true false else elif while class const return break continue import switch match super typeof debug goto".split(" ")]);
  }

  nextName() {
    let name = "";
    let n = this.counter++;
    do {
      name = String.fromCharCode(97 + (n % 26)) + name; // a-z
      n = Math.floor(n / 26);
    } while (n > 0);
    return name;
  }

  /**
   * @param {string} original
   * @return {string} minified
   */
  getName(original) {
    if (!this.map.has(original)) {
      let newName = this.nextName();
      while (this.reserved.has(newName)) newName = this.nextName();
      this.reserved.add(newName);
      this.map.set(original, newName);
      this.reverse.set(newName, original);
    }
    return this.map.get(original);
  }
}
