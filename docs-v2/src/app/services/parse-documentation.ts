import { marked, type Token } from 'marked';
import type { Documentation, MemberDocumentation } from '../models/documentation';

const Placements = new Set([
  'AfterProperties', 'AfterMethods', 'AfterEvents', 'AfterFunctions', 'AfterItems',
  'AfterSummary', 'BeforeMembers', 'AfterMembers',
]);

function Render(tokens: Token[]) {
  return marked.parser(tokens).trim();
}

function ParseMember(tokens: Token[]): MemberDocumentation {
  const description: Token[] = [];
  const parameterIntro: Token[] = [];
  const parameters = new Map<string, Token[]>();
  const returns: Token[] = [];
  const extra: Token[] = [];
  let current = description;
  let inParameters = false;

  for (const token of tokens) {
    if (token.type === 'heading') {
      if (token.depth === 3 && token.text === 'Docs::Parameters') {
        inParameters = true;
        current = parameterIntro;
        continue;
      }
      if (token.depth === 3 && token.text === 'Docs::Returns') {
        inParameters = false;
        current = returns;
        continue;
      }
      if (inParameters && token.depth === 4 && token.text.startsWith('Parameter::')) {
        current = [];
        parameters.set(token.text.slice('Parameter::'.length), current);
        continue;
      }
      // Ordinary sections such as "Example" resume the member's prose.
      if (token.depth <= 3 && current !== description) {
        inParameters = false;
        current = extra;
      }
    }
    current.push(token);
  }

  return {
    description: Render(description),
    parameterIntro: Render(parameterIntro),
    parameters: new Map(Array.from(parameters, ([name, content]) => [name, Render(content)])),
    returns: Render(returns),
    extra: Render(extra),
  };
}

export function ParseDocumentation(markdown: string): Documentation {
  const introduction: Token[] = [];
  const placements = new Map<string, Token[]>();
  const members = new Map<string, Token[]>();
  let current = introduction;

  // Only top-level heading tokens act as directives. Code blocks and quotes stay intact.
  for (const token of marked.lexer(markdown)) {
    if (token.type === 'heading' && token.depth === 2) {
      if (token.text.startsWith('Member::')) {
        current = [];
        members.set(token.text.slice('Member::'.length), current);
        continue;
      }
      const placement = token.text.slice('Docs::'.length);
      if (token.text.startsWith('Docs::') && Placements.has(placement)) {
        current = [];
        placements.set(placement, current);
        continue;
      }
    }
    current.push(token);
  }

  return {
    introduction: Render(introduction),
    placements: new Map(Array.from(placements, ([name, content]) => [name, Render(content)])),
    members: new Map(Array.from(members, ([name, content]) => [name, ParseMember(content)])),
  };
}
