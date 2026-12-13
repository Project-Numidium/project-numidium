import { NgTemplateOutlet } from '@angular/common';
import { Component, computed, inject } from '@angular/core';
import { RouterLink, RouterLinkActive } from '@angular/router';
import type { DeclarationNode } from '../../models/specification';
import { SpecService } from '../../services/spec-service';
import { Input } from '../input/input';
import { ExpansionPanel } from '../expansion-panel/expansion-panel';

@Component({
  imports: [Input, ExpansionPanel, NgTemplateOutlet, RouterLink, RouterLinkActive],
  selector: 'app-sidebar',
  styleUrl: './sidebar.css',
  templateUrl: './sidebar.html',
})
export class Sidebar {
  protected readonly Spec = inject(SpecService);
  protected readonly Sections = computed(() => [
    { title: 'Data types', path: 'datatypes', nodes: this.Spec.GetHierarchy('DataType') },
    {
      title: 'Classes',
      path: 'classes',
      nodes: this.Spec.GetHierarchy('Object', 'Type'),
      groups: [
        { title: 'Services', nodes: this.Spec.GetHierarchy('Service') },
      ],
    },
    { title: 'Enums', path: 'enums', nodes: this.Spec.GetHierarchy('Enum') },
    { title: 'Libraries', path: 'libraries', nodes: this.Spec.GetHierarchy('Library') },
    this.InterfaceSection(),
  ]);

  protected readonly Globals = computed(() => this.Spec.GetDeclarationsByKind('Global'));
  protected readonly Namespaces = computed(() => this.Spec.GetHierarchy('Namespace'));

  private InterfaceSection() {
    const nodes: DeclarationNode[] = [];
    const folders = new Map<string, DeclarationNode[]>();
    for (const node of this.Spec.GetHierarchy('Interface')) {
      const folder = node.declaration.interfaceGroup;
      if (!folder) {
        nodes.push(node);
        continue;
      }
      if (!folders.has(folder)) folders.set(folder, []);
      folders.get(folder)!.push(node);
    }

    const groups = Array.from(folders, ([folder, entries]) => ({
      title: folder === 'morrowind' ? 'Morrowind UI' : folder,
      nodes: entries,
    }));
    return { title: 'Lua Interfaces', path: 'interfaces', nodes, groups };
  }
}
