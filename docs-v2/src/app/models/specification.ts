import type { Declaration } from '../../../../luau-spec/schema';

export type { ApiSpec as Specification, Declaration, Callable, Property, Type, Signature } from '../../../../luau-spec/schema';
export type DeclarationKind = Declaration['kind'];

const Categories: Record<DeclarationKind, string> = {
  DataType: 'datatypes',
  Object: 'classes',
  Service: 'classes',
  Type: 'classes',
  Enum: 'enums',
  Library: 'libraries',
  Global: 'globals',
  Namespace: 'namespaces',
  Interface: 'interfaces',
};

export function ReferencePath(declaration: Declaration) {
  return '/reference/' + Categories[declaration.kind] + '/' + declaration.name;
}

export interface DeclarationNode {
  declaration: Declaration;
  children: DeclarationNode[];
}
