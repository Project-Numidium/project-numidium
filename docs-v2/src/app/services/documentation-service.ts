import { Injectable, resource } from '@angular/core';
import type { Documentation } from '../models/documentation';
import { ParseDocumentation } from './parse-documentation';

@Injectable({ providedIn: 'root' })
export class DocumentationService {
  private readonly Source = resource({
    loader: async () => {
      const docs = await import('../../../../luau-spec/dist/numidium-v2.docs.json');
      return new Map<string, string>(Object.entries(docs.default));
    },
  });

  public readonly Error = this.Source.error;
  public readonly IsLoading = this.Source.isLoading;
  private readonly Pages = new Map<string, Documentation>();

  public GetDocumentation(name: string) {
    const cached = this.Pages.get(name);
    if (cached) return cached;
    if (!this.Source.hasValue()) return;

    const page = ParseDocumentation(this.Source.value().get(name) ?? '');
    this.Pages.set(name, page);
    return page;
  }
}
