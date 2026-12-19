import { computed, Injectable, resource } from '@angular/core';
import { DeclarationKind, DeclarationNode, Specification } from '../models/specification';

@Injectable({ providedIn: 'root' })
export class SpecService {
  private readonly Spec = resource({
    loader: async () => {
      const spec = await import('../../../../luau-spec/dist/numidium-v2.json');
      return spec.default as Specification;
    },
  });
  public readonly Error = this.Spec.error;
  public readonly IsLoading = this.Spec.isLoading;

  private readonly Declarations = computed(() => {
    if (!this.Spec.hasValue()) return [];

    return [...this.Spec.value().declarations].sort((a, b) => a.name.localeCompare(b.name));
  });

  public GetDeclarationByName(name: string) {
    return this.Declarations().find(item => item.name === name);
  }

  public GetDeclarationsByKind(...kinds: DeclarationKind[]) {
    return this.Declarations().filter(item => kinds.includes(item.kind));
  }

  public GetHierarchy(...kinds: DeclarationKind[]): DeclarationNode[] {
    const nodes = new Map<string, DeclarationNode>();
    const roots: DeclarationNode[] = [];

    // A child may appear before its parent in the spec.
    for (const declaration of this.GetDeclarationsByKind(...kinds)) {
      nodes.set(declaration.name, { declaration, children: [] });
    }

    for (const node of nodes.values()) {
      const parentName = node.declaration.extends;
      const parent = parentName && nodes.get(parentName);
      if (parent) parent.children.push(node);
      else roots.push(node);
    }

    return roots;
  }
}
