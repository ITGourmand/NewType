import assert from 'node:assert/strict';
import { test } from 'node:test';
import { pathToFileURL } from 'node:url';

const { default: createModule } = await import(pathToFileURL(process.env.WEB_MODULE).href);
const newtype = await createModule();
const { Number: Exact } = newtype;

test('a number is built from any number of JavaScript and from an expression', () => {
    assert.ok(new Exact(7).equals('7'));
    assert.ok(new Exact(0.1).equals('1/10'));
    assert.ok(new Exact(-1.5e-7).equals('-15/10^8'));
    assert.ok(new Exact(2n ** 70n).equals('2^70'));
    assert.ok(new Exact('1/3 + 1/6').equals(0.5));
    assert.ok(new Exact(new Exact('sqrt(8)')).equals('2 sqrt(2)'));
    assert.throws(() => new Exact('1 +'), { name: 'SyntaxError' });
    for (const invalid of [NaN, Infinity]) {
        assert.throws(() => new Exact(invalid));
    }
    for (const invalid of [undefined, null, {}, [], true, Symbol('x')]) {
        assert.throws(() => new Exact(invalid), { name: 'TypeError' });
    }
});

test('operations are exact and take any number', () => {
    const third = new Exact('1/3');
    assert.equal(third.add(third).add(third).text(), '1');
    assert.equal(third.multiply(3n).text(), '1');
    assert.equal(third.subtract('1/2').text(), '-1/6');
    assert.equal(third.divide(0.25).text(), '4/3');
    assert.equal(new Exact(-7).remainder(3).text(), '-1');
    assert.equal(new Exact('0.1').add('0.2').text(), '0.3');
    assert.equal(third.negate().absolute().text(), '1/3');
    assert.deepEqual([third.compare(0.3), third.compare('1/3'), third.compare(1)], [1, 0, -1]);
    assert.deepEqual([third.sign(), third.isInteger(), third.isFraction(), third.isIrrational(), third.isGiant()], [1, false, true, false, false]);
    assert.throws(() => third.divide(0), { name: 'RangeError', message: /division by zero/ });
    assert.throws(() => third.add({}), { name: 'TypeError' });
    assert.throws(() => third.add('nothing'), { name: 'SyntaxError' });
});

test('random operations agree with BigInt', () => {
    let seed = 20261222n;
    const random = (bits) => {
        let value = 0n;
        for (let done = 0; done < bits; done += 32) {
            seed = (seed * 6364136223846793005n + 1442695040888963407n) % (1n << 64n);
            value = (value << 32n) | (seed >> 32n);
        }
        return seed & 1n ? -value : value;
    };
    for (let round = 0; round < 300; round += 1) {
        const left = random(32 + round * 7);
        const right = random(32 + round * 3);
        const number = new Exact(left);
        assert.equal(number.add(right).toBigInt(), left + right);
        assert.equal(number.subtract(right).toBigInt(), left - right);
        assert.equal(number.multiply(right).toBigInt(), left * right);
        assert.equal(number.compare(right), left < right ? -1 : left > right ? 1 : 0);
        if (right !== 0n) {
            assert.equal(number.divide(right).truncate().toBigInt(), left / right);
            assert.equal(number.remainder(right).toBigInt(), left % right);
        }
    }
});

test('irrational numbers and giants keep their exact form', () => {
    assert.equal(newtype.sqrt(8).text(), '2*sqrt(2)');
    assert.ok(newtype.sqrt('3 + 2 sqrt(2)').equals('1 + sqrt(2)'));
    assert.equal(newtype.sin(newtype.pi().divide(6)).text(), '0.5');
    assert.equal(newtype.log(8, 2).text(), '3');
    assert.ok(newtype.log(newtype.e()).equals(1));
    assert.equal(newtype.root(-32, 5).text(), '-2');
    assert.equal(newtype.power(2, 200).text(), '1606938044258990275541962092341162602522202993782792835301376');
    assert.equal(newtype.power('2/3', -2).exactText(), '9/4');
    assert.equal(newtype.power(2, 0.5).text(), 'sqrt(2)');
    assert.equal(newtype.power(newtype.power(2, '1/2'), 2).text(), '2');
    const giant = new Exact('10**40**40').subtract(1);
    assert.ok(giant.isGiant() && giant.isInteger());
    assert.equal(giant.exactText(), '10^12089258196146291747061760000000000000000000000000000000000000000 - 1');
    assert.equal(giant.preview(3), '999...999 (12089258196146291747061760000000000000000000000000000000000000000 digits)');
    assert.equal(giant.remainder(97).text(), '34');
    assert.throws(() => newtype.sqrt(-1), { name: 'RangeError' });
    assert.throws(() => giant.toBigInt(), { name: 'RangeError' });
});

test('digits are rounded once, or streamed', () => {
    const pi = newtype.pi();
    assert.equal(pi.text({ digits: 10 }), '3.141592654');
    assert.equal(pi.text({ places: 4, rounding: 'floor' }), '3.1415');
    assert.equal(new Exact('5/2').text({ places: 2 }), '2.50');
    assert.ok(new Exact('2/3').rounded({ places: 3 }).equals('0.667'));
    assert.deepEqual([pi.floor().text(), pi.ceil().text(), pi.negate().truncate().text()], ['3', '4', '-3']);
    assert.equal(pi.toDouble(), Math.PI);
    const stream = pi.digits();
    assert.equal(stream.read(10), '3.14159265');
    assert.equal(stream.read(5), '35897');
    assert.equal(new Exact('5/4').digits().read(100), '1.25');
    assert.equal(new Exact(2n ** 1000n).preview(), '10715086071862673209...24386837205668069376 (302 digits)');
    for (const options of [{}, { digits: 3, places: 3 }, { digits: 0 }, { digits: 1.5 }, { places: 2, rounding: 'up' }, 3, null]) {
        assert.throws(() => pi.text(options), { name: 'RangeError' });
    }
    for (const count of [-1, 1.5, NaN, Infinity, 2 ** 32]) {
        assert.throws(() => pi.preview(count), { name: 'RangeError' });
        assert.throws(() => stream.read(count), { name: 'RangeError' });
    }
    assert.equal(stream.read(5), '93238');
});

test('deep texts and endless recursions give a value or an error, never a crash', () => {
    assert.equal(newtype.evaluate('('.repeat(50_000) + '7' + ')'.repeat(50_000)), '7');
    assert.equal(newtype.evaluate('-'.repeat(50_001) + '7'), '-7');
    assert.equal(newtype.evaluate('sum(n) = if(n <= 0, 0, n + sum(n - 1)); sum(9000)').split('\n')[1], '40504500');
    assert.throws(() => newtype.evaluate('f(x) = f(x + 1) + 1; f(1)'), { name: 'SyntaxError', message: /without end/ });
    assert.ok(newtype.evaluate('sin('.repeat(200) + '1' + ')'.repeat(200)).startsWith('0.'));
    assert.throws(() => newtype.evaluate('sin('.repeat(300) + '1' + ')'.repeat(300)), { name: 'RangeError' });
    assert.equal(newtype.evaluate('1 + 1'), '2');
});

test('a loop counts exactly', () => {
    let total = new Exact('10^19');
    for (let index = 0; index < 5000; index += 1) {
        total = total.add(0.1);
    }
    assert.equal(total.text(), '10000000000000000500');
});

test('a repeating fraction shows its block and its fraction', () => {
    assert.equal(newtype.evaluate('1/7 + 1/14').split('\n')[1], '= 0.2(142857) = 3/14');
});

test('integer powers are exact', () => {
    assert.equal(newtype.evaluate('2^100'), (2n ** 100n).toString());
});

test('large products give the same digits as BigInt', () => {
    const expected = (3n ** 30000n * 7n ** 30000n).toString();
    assert.equal(newtype.evaluate('3^30000 * 7^30000'), expected);
});

test('large products that run several transforms succeed', () => {
    assert.match(newtype.evaluate('3^300000 * 7^300000'), /^614356101411819751966261347855\d+$/);
});

test('long results show their ends, or are cut after one million characters', () => {
    assert.equal(newtype.evaluate('10^(10^7) + 1'), '1000000000000000000000000...0000000000000000000000001 (10000001 digits)');
    const calculator = new newtype.Calculator();
    calculator.streamEverything = true;
    const text = calculator.evaluate('10^(10^7) + 1');
    assert.equal(text.length, 1_000_003);
    assert.ok(text.startsWith('1000') && text.endsWith('...'));
});

test('syntax errors throw SyntaxError', () => {
    assert.throws(() => newtype.evaluate('1 +'), { name: 'SyntaxError', message: /operand expected/ });
});

test('division by zero throws RangeError', () => {
    assert.throws(() => newtype.evaluate('1/0'), { name: 'RangeError', message: /division by zero/ });
});

test('a calculator keeps its names, its last result and its settings', () => {
    const calculator = new newtype.Calculator();
    try {
        calculator.digits = 5;
        assert.equal(calculator.evaluate('pi'), '3.14159...\n= pi');
        assert.equal(calculator.evaluate('ans * 2'), '6.28318...\n= 2*pi');
        calculator.setValue('price', 19.99);
        assert.equal(calculator.evaluate('total(n) = n * price; total(3)'), 'total(n) = n * price\n59.97');
        assert.ok(calculator.compute('x = 1/3; 3x').equals(1));
        assert.equal(calculator.compute('x < 1'), true);
        assert.equal(calculator.compute('f(a) = a'), undefined);
        assert.ok(calculator.valueOf('x').equals('1/3'));
        assert.equal(calculator.valueOf('y'), undefined);
        assert.throws(() => calculator.setValue('pi', 3), { name: 'SyntaxError' });
        calculator.scientificNotation = true;
        assert.equal(calculator.evaluate('1/8'), '1.25e-1');
        calculator.scientificNotation = false;
        calculator.decimalMode = true;
        assert.equal(calculator.evaluate('2/3'), '0.66666');
        assert.equal(calculator.maximumCharacters, 1_000_000);
        calculator.maximumCharacters = 3;
        assert.equal(calculator.evaluate('2^20'), '104...');
        calculator.maximumCharacters = Infinity;
        assert.equal(calculator.maximumCharacters, Infinity);
        assert.equal(calculator.evaluate('2^20'), '1048576');
    } finally {
        calculator.delete();
    }
});

test('invalid settings throw RangeError', () => {
    const calculator = new newtype.Calculator();
    assert.throws(() => { calculator.digits = 0; }, RangeError);
    assert.throws(() => { calculator.maximumCharacters = 0.5; }, RangeError);
    assert.equal(calculator.digits, 50);
    assert.throws(() => newtype.setDecisionDigits(0), RangeError);
    assert.equal(newtype.decisionDigits(), 3000);
});

test('version and help', () => {
    assert.match(newtype.version(), /^\d+\.\d+\.\d+/);
    assert.match(newtype.helpText(), /:digits N/);
});

test('a computation beyond the memory budget throws RangeError', () => {
    const previous = newtype.memoryBudget();
    newtype.setMemoryBudget(1 << 20);
    try {
        assert.throws(() => newtype.evaluate('7^3000000'), { name: 'RangeError', message: /memory budget/ });
        assert.equal(newtype.evaluate('2^10'), '1024');
    } finally {
        newtype.setMemoryBudget(previous);
    }
    assert.equal(newtype.memoryBudget(), previous);
    assert.ok(newtype.memoryInUse() >= 0);
});

test('settings take whole numbers only, and are never cut to 32 bits', () => {
    const calculator = new newtype.Calculator();
    for (const value of [2 ** 32 + 50, 3.7, -1, 0, NaN, Infinity, 2 ** 60, undefined]) {
        assert.throws(() => { calculator.digits = value; }, { name: 'RangeError' });
        assert.equal(calculator.digits, 50);
    }
    for (const value of [3.7, -1, 0, NaN, 2 ** 60]) {
        assert.throws(() => newtype.setDecisionDigits(value), { name: 'RangeError' });
        assert.throws(() => newtype.setMemoryBudget(value === 2 ** 60 ? -1 : value), { name: 'RangeError' });
    }
    const previous = newtype.decisionDigits();
    newtype.setDecisionDigits(2 ** 32 + 5);
    assert.equal(newtype.decisionDigits(), 2 ** 32 + 5);
    newtype.setDecisionDigits(previous);
    for (const options of [{ digits: 2 ** 32 + 2 }, { places: 2 ** 32 + 2 }, { places: 2 ** 53 }, { digits: NaN }, { digits: '5' }, { digits: 5n }, { digits: null }]) {
        assert.throws(() => new Exact('1/3').text(options), { name: 'RangeError' });
    }
    calculator.delete();
});

test('what is no number says so by its error', () => {
    const third = new Exact('1/3');
    for (const value of [NaN, Infinity, -Infinity]) {
        for (const use of [() => new Exact(value), () => third.add(value), () => newtype.sqrt(value), () => third.compare(value)]) {
            assert.throws(use, { name: 'RangeError' });
        }
    }
    for (const value of [undefined, null, true, {}, [], [1], () => 1, Symbol('x'), new Date(), { toString: () => '5' }, { valueOf: () => 5 }]) {
        for (const use of [() => new Exact(value), () => third.multiply(value), () => newtype.sin(value)]) {
            assert.throws(use, { name: 'TypeError' });
        }
    }
    for (const text of ['', ' ', '\0', '1\0', '\ud800', '1\u{1f600}', '\u0661', '1;2', 'x = 1', '1 < 2', '('.repeat(50_000)]) {
        assert.throws(() => third.add(text), { name: 'SyntaxError' });
    }
    for (const use of [() => newtype.root(2, 0), () => newtype.root(2, 0.5), () => newtype.log(5, 1), () => newtype.asin(2), () => newtype.ln(0), () => newtype.power(0, -1), () => newtype.power(2, '10^30')]) {
        assert.throws(use, (error) => error.name === 'RangeError' && !error.message.includes('position'));
    }
    const deleted = new Exact(5);
    deleted.delete();
    assert.throws(() => third.add(deleted));
    assert.throws(() => deleted.text());
    assert.equal(third.add(third).text(), '2/3');
});

test('a number deleted while its options are read keeps its digits until the end of the call', () => {
    const number = new Exact('1/7');
    assert.equal(number.text({ get digits() { number.delete(); return 5; } }), '0.14286');
    const other = new Exact('1/7');
    assert.throws(() => other.rounded({ get places() { throw new TypeError('mine'); } }), { name: 'TypeError', message: 'mine' });
    assert.ok(other.equals('1/7'));
});

test('numbers have lengths beyond 32 bits', () => {
    assert.equal(newtype.evaluate('10^(2^32) + 1').split('\n')[0], '1000000000000000000000000...0000000000000000000000001 (4294967297 digits)');
    assert.equal(newtype.evaluate('10^(18 * 2^32) - 1').split('\n')[0], '9999999999999999999999999...9999999999999999999999999 (77309411328 digits)');
    assert.equal(newtype.evaluate('(10^(18 * 2^32) + 1) % 1000003'), String(powerModulo(10n, 18n * 2n ** 32n, 1000003n) + 1n));
    const calculator = new newtype.Calculator();
    calculator.decimalMode = true;
    assert.match(calculator.evaluate('(10^(10^10) - 1) * 3 + 10^(-10^10)'), /^2999/);
    calculator.delete();
    const seventh = new Exact('10^(10^10) / 7');
    assert.equal(seventh.digits().read(20), '14285714285714285714');
    assert.equal(seventh.text({ places: 1 }), '1/7*10^10000000000 + 2/7*10^-1');
    assert.throws(() => seventh.floor().toBigInt(), { name: 'RangeError' });
});

function powerModulo(base, exponent, modulus) {
    let result = 1n;
    for (let power = base % modulus; exponent > 0n; exponent >>= 1n, power = (power * power) % modulus) {
        result = exponent & 1n ? (result * power) % modulus : result;
    }
    return result;
}

test('a reading of digits that fails loses none of them', () => {
    const previous = newtype.memoryBudget();
    const stream = newtype.exp('1/3').digits();
    assert.equal(stream.read(8), '1.395612');
    newtype.setMemoryBudget(newtype.memoryInUse() + 20_000);
    try {
        assert.throws(() => stream.read(1_000_000), { name: 'RangeError', message: /memory budget/ });
    } finally {
        newtype.setMemoryBudget(previous);
    }
    assert.equal('1.395612' + stream.read(3000), newtype.exp('1/3').digits().read(3008));
});

test('random lines give a value or an error, never a dead module', () => {
    const operands = ['0', '1', '7', '-2', 'pi', '1/3', '10^30', 'ln(0)', 'sqrt(8)', '7^777', 'ans', '1e99'];
    const pieces = ['+', '-', '*', '/', '%', '^', ' == ', ';', '(', ')', '.', 'e', 'sin(', 'x', '=', '<', ',', '!', 'if(', ' and ', '\0', '\u00e9', '\ud800'];
    const previous = newtype.memoryBudget();
    newtype.setMemoryBudget(newtype.memoryInUse() + (32 << 20));
    const calculator = new newtype.Calculator();
    calculator.maximumCharacters = 200;
    let seed = 20261222;
    const random = (limit) => {
        seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff;
        return (seed >> 8) % limit;
    };
    const names = new Set();
    for (let round = 0; round < 3000; round += 1) {
        // Operands and operators one after the other half of the time.
        const isLikely = random(2) === 0;
        const line = Array.from({ length: random(12) }, (_, index) => (isLikely && index % 2 === 0 ? operands[random(operands.length)] : pieces[random(isLikely ? 8 : pieces.length)])).join('');
        try {
            calculator.evaluate(line);
        } catch (error) {
            names.add(error.name);
        }
    }
    newtype.setMemoryBudget(previous);
    assert.deepEqual([...names].sort(), ['RangeError', 'SyntaxError']);
    assert.equal(calculator.evaluate('1/3 + 1/6'), '0.5');
    calculator.delete();
});
