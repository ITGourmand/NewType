import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { test } from 'node:test';
import { pathToFileURL } from 'node:url';

const address = pathToFileURL(process.env.WEB_MODULE).href;
const page = await readFile(new URL('../index.html', import.meta.url), 'utf8');
const shownFirst = page.match(/id="expression".* value="([^"]+)"/)[1];
const examples = JSON.parse(page.match(/const examples = (\[.*\]);/)[1].replaceAll("'", '"'));

// The code that the page runs in a worker, and its answer to an expression.
const calculations = page.match(/^const calculations = ([^]*?^\});$/m)[1];
let receive;
const send = Function('postMessage', `let onmessage; (${calculations})(); return onmessage;`)((answer) => receive(answer));
const answerTo = (expression) => new Promise((resolve) => {
    receive = resolve;
    send({ data: { address, expression, digits: 50 } });
});

const assertFigureIsStraight = ({ x, sign, curves }, expression) => {
    const exactNumbers = curves.find(({ name }) => name === 'NewType').values;
    assert.ok(exactNumbers.every(({ multiple, text }) => multiple === sign && text === x), expression);
};

test('the demo page answers its expressions, whose figures show doubles falling to 0 and NewType on a straight line', async () => {
    assert.ok(examples.length > 0);
    for (const expression of [shownFirst, ...examples]) {
        const { text, figure } = await answerTo(expression);
        assert.notEqual(text, '', expression);
        assertFigureIsStraight(figure, expression);
        assert.equal(figure.curves.find(({ name }) => name === 'double').values.at(-1).text, '0', expression);
    }
});

test('the figure of the demo page takes numbers of any size', async () => {
    for (const expression of ['0', '-1/3', '10^300', '10^-400', '10^10^30', '-exp(10^6)', 'tanh(4000)', '1 - tanh(4000)']) {
        assertFigureIsStraight((await answerTo(expression)).figure, expression);
    }
});

test('the demo page draws no figure for an answer that is not a number', async () => {
    for (const [expression, answer] of [['1 < 2', /^true$/], ['f(x) = x^2', /^f\(x\) = x\^2$/], ['1/0', /zero/], ['1 +', /incomplete/]]) {
        const { text, figure } = await answerTo(expression);
        assert.match(text, answer);
        assert.equal(figure, undefined, expression);
    }
});
