import { Component, computed, inject, input } from '@angular/core';
import { RouterLink } from '@angular/router';
import { ReferencePath } from '../../models/specification';
import { SpecService } from '../../services/spec-service';
import type { Part } from './format-type';

@Component({
  selector: 'app-reference-signature',
  imports: [RouterLink],
  template: `
    @for (part of Parts(); track $index) {
      @if (part.link) {
        <a [routerLink]="part.link">{{ part.text }}</a>
      } @else {
        <ng-container>{{ part.text }}</ng-container>
      }
    }
  `,
  styles: ':host { white-space: pre-wrap; overflow-wrap: anywhere; }',
})
export class ReferenceSignature {
  private readonly Spec = inject(SpecService);
  public readonly Content = input.required<Part[]>();

  protected readonly Parts = computed(() => this.Content().map(part => {
    const declaration = part.reference && this.Spec.GetDeclarationByName(part.reference);
    return { text: part.text, link: declaration ? ReferencePath(declaration) : undefined };
  }));
}
