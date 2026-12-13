import type { Signature, Type } from '../../models/specification';

export interface Part {
  text: string;
  reference?: string;
}

function Join(parts: Part[][], separator = ', '): Part[] {
  return parts.flatMap((part, index) => index ? [{ text: separator }, ...part] : part);
}

export function Generics(signature: Pick<Signature, 'generics'>): string {
  const names = signature.generics?.map(item => item.name + (item.pack ? '...' : ''));
  return names?.length ? '<' + names.join(', ') + '>' : '';
}

export function FormatSignature(signature: Signature, arrow = ': ', depth = 0): Part[] {
  const parameters = signature.parameters.map(parameter => {
    const type = FormatType(parameter.type, depth);
    return parameter.name ? [{ text: parameter.name + ': ' }, ...type] : type;
  });
  return [
    { text: Generics(signature) + '(' },
    ...Join(parameters),
    { text: ')' + arrow },
    ...FormatReturns(signature.returns, depth),
  ];
}

export function FormatReturns(types: Type[], depth = 0): Part[] {
  if (types.length === 1) return FormatType(types[0], depth);
  return [{ text: '(' }, ...Join(types.map(type => FormatType(type, depth))), { text: ')' }];
}

function FormatTable(type: Extract<Type, { kind: 'Table' }>, depth: number): Part[] {
  const fields = type.fields.map(field => [
    { text: field.name + ': ' },
    ...FormatType(field.type, depth + 1),
  ]);
  if (type.indexer) {
    fields.push([
      { text: '[' }, ...FormatType(type.indexer.key, depth + 1),
      { text: ']: ' }, ...FormatType(type.indexer.value, depth + 1),
    ]);
  }
  if (fields.length < 2) return [{ text: '{ ' }, ...Join(fields), { text: ' }' }];

  const indent = '\n' + '  '.repeat(depth);
  return [{ text: '{' + indent + '  ' }, ...Join(fields, ',' + indent + '  '), { text: indent + '}' }];
}

function Grouped(type: Type, depth: number) {
  const parts = FormatType(type, depth);
  if (type.kind === 'Union' || type.kind === 'Intersection' || type.kind === 'Function') {
    return [{ text: '(' }, ...parts, { text: ')' }];
  }
  return parts;
}

export function FormatType(type: Type, depth = 0): Part[] {
  switch (type.kind) {
    case 'Primitive': return [{ text: type.name }];
    case 'Literal': return [{ text: JSON.stringify(type.value) }];
    case 'GenericPack': return [{ text: type.name + '...' }];
    case 'Pack': return FormatReturns(type.returns, depth);
    case 'Optional': return [...Grouped(type.value, depth), { text: '?' }];
    case 'Variadic': return [{ text: '...' }, ...Grouped(type.element, depth)];
    case 'Array': return [{ text: '{ ' }, ...FormatType(type.element, depth), { text: ' }' }];
    case 'Union':
    case 'Intersection':
      return Join(type.types.map(part => Grouped(part, depth)), type.kind === 'Union' ? ' | ' : ' & ');
    case 'Table': return FormatTable(type, depth);
    case 'Function': return FormatSignature(type, ' -> ', depth);
    case 'Reference': {
      const name = type.prefix ? type.prefix + '.' + type.name : type.name;
      const parts: Part[] = [{ text: name, reference: type.name }];
      if (type.arguments) {
        parts.push({ text: '<' }, ...Join(type.arguments.map(arg => FormatType(arg, depth))), { text: '>' });
      }
      return parts;
    }
  }
}
