import { Title } from '@angular/platform-browser';
import { afterRenderEffect, Component, computed, ElementRef, inject, viewChild, ViewEncapsulation } from '@angular/core';
import { toSignal } from '@angular/core/rxjs-interop';
import { ActivatedRoute, RouterLink } from '@angular/router';
import { Sidebar } from '../../components/sidebar/sidebar';
import { Markdown } from '../../components/markdown/markdown';
import { ReferenceMember } from '../../components/reference-member/reference-member';
import { ReferenceSummary } from '../../components/reference-summary/reference-summary';
import { ReferenceSignature } from '../../components/reference-signature/reference-signature';
import { SignatureDetails } from '../../components/signature-details/signature-details';
import { FormatType, Generics } from '../../components/reference-signature/format-type';
import { MemberGroups } from '../../models/reference';
import { Declaration, ReferencePath } from '../../models/specification';
import { DocumentationService } from '../../services/documentation-service';
import { SpecService } from '../../services/spec-service';

@Component({
  imports: [Sidebar, RouterLink, Markdown, ReferenceSummary, ReferenceMember, ReferenceSignature, SignatureDetails],
  selector: 'app-reference-page',
  styleUrl: './reference-page.css',
  templateUrl: './reference-page.html',
  encapsulation: ViewEncapsulation.None,
})
export class ReferencePage {
  private readonly Route = inject(ActivatedRoute);
  private readonly Params = toSignal(this.Route.paramMap);
  private readonly Fragment = toSignal(this.Route.fragment);
  private readonly Title = inject(Title);
  private readonly Article = viewChild<ElementRef<HTMLElement>>('article');
  protected readonly Spec = inject(SpecService);
  protected readonly Documentation = inject(DocumentationService);

  protected readonly Page = computed(() => {
    const params = this.Params();
    const name = params?.get('name');
    if (!name) return;

    const declaration = this.Spec.GetDeclarationByName(name);
    if (!declaration) return;
    const path = ReferencePath(declaration);
    const category = params?.get('category');
    // Keep bookmarks made before the Morrowind UI declarations moved.
    const oldCategory = name === 'MorrowindUI' ? 'namespaces' : 'classes';
    const oldLink = declaration.interfaceGroup === 'morrowind' && category === oldCategory;
    if (!oldLink && path !== '/reference/' + category + '/' + name) return;

    return {
      name,
      path,
      declaration,
      generics: Generics(declaration),
      alias: 'type' in declaration ? FormatType(declaration.type) : undefined,
      callable: 'type' in declaration && declaration.type.kind === 'Function' ? declaration.type : undefined,
      groups: MemberGroups(declaration),
      ancestors: this.GetAncestors(declaration),
      docs: this.Documentation.GetDocumentation(name),
    };
  });

  constructor() {
    // Wait for both lazy bundles before resolving links into a freshly rendered article.
    afterRenderEffect(() => {
      const page = this.Page();
      const article = this.Article()?.nativeElement;
      const fragment = this.Fragment();
      if (!article) return;

      this.Title.setTitle((page?.name ?? 'Reference not found') + ' · Project Numidium Luau API');
      const target = fragment && article.ownerDocument.getElementById(fragment);
      if (target && article.contains(target)) target.scrollIntoView?.();
      else article.scrollTop = 0;
    });
  }

  private GetAncestors(declaration: Declaration) {
    const ancestors = [];
    const seen = new Set([declaration.name]);
    let name = declaration.extends;
    while (name && !seen.has(name)) {
      const parent = this.Spec.GetDeclarationByName(name);
      if (!parent) break;
      seen.add(name);
      ancestors.push({ name, path: ReferencePath(parent), groups: MemberGroups(parent) });
      name = parent.extends;
    }
    return ancestors;
  }
}
