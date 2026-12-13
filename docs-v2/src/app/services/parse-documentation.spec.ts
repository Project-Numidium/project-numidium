import { ParseDocumentation } from './parse-documentation';

describe('Documentation headings', () => {
  it('preserves ordinary headings, fenced examples and quotes', () => {
    const docs = ParseDocumentation([
      '## Usage', '', '~~~luau', '## Member::Fake', '~~~', '',
      '> ## Member::Quoted', '', '## docs::AfterSummary', '', '## Member::Run', 'Runs.',
    ].join('\n'));

    expect(docs.introduction).toContain('<h2>Usage</h2>');
    expect(docs.introduction).toContain('## Member::Fake');
    expect(docs.introduction).toContain('docs::AfterSummary');
    expect([...docs.members.keys()]).toEqual(['Run']);
  });

  it('places each reserved section independently', () => {
    const placements = [
      'AfterProperties', 'AfterMethods', 'AfterEvents', 'AfterFunctions',
      'AfterItems', 'AfterSummary', 'BeforeMembers', 'AfterMembers',
    ];
    const source = placements.map(key => '## Docs::' + key + '\n' + key).join('\n\n');
    const docs = ParseDocumentation(source);
    for (const key of placements) expect(docs.placements.get(key)).toBe('<p>' + key + '</p>');
  });

  it('separates parameters, returns and ordinary member subsections', () => {
    const docs = ParseDocumentation([
      '## Member::Add', 'Adds values.', '### Docs::Parameters',
      '#### Parameter::x', 'First.', '#### Parameter::y', 'Second.',
      '### Docs::Returns', 'Sum.', '### Example', 'Add(1, 2)',
      '## Member::Subtract', 'Subtracts values.',
    ].join('\n'));
    const add = docs.members.get('Add')!;
    expect(add.parameters.get('x')).toBe('<p>First.</p>');
    expect(add.parameters.get('y')).toBe('<p>Second.</p>');
    expect(add.returns).toBe('<p>Sum.</p>');
    expect(add.extra).toContain('<h3>Example</h3>');
    expect(docs.members.get('Subtract')?.description).toBe('<p>Subtracts values.</p>');
  });
});
