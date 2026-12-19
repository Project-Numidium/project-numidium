import { Component, computed, input } from '@angular/core';
import type { MemberDocumentation } from '../../models/documentation';
import type { Member, MemberGroup } from '../../models/reference';
import type { Declaration } from '../../models/specification';
import { Markdown } from '../markdown/markdown';
import { FormatSignature, FormatType } from '../reference-signature/format-type';
import { SignatureDetails } from '../signature-details/signature-details';
import { ReferenceSignature } from '../reference-signature/reference-signature';

@Component({
  selector: 'app-reference-member',
  imports: [Markdown, ReferenceSignature, SignatureDetails],
  styleUrl: './reference-member.css',
  templateUrl: './reference-member.html',
})
export class ReferenceMember {
  public readonly Owner = input.required<Declaration>();
  public readonly Group = input.required<MemberGroup>();
  public readonly Member = input.required<Member>();
  public readonly Docs = input<MemberDocumentation>();

  protected readonly Prefix = computed(() => {
    const owner = this.Owner();
    if (owner.name === 'lua') return '';
    if (this.Group().title === 'Items') return 'Numidium.Enum.' + owner.name + '.';
    return owner.name + (this.Group().title === 'Methods' ? ':' : '.');
  });

  protected readonly Signatures = computed(() => {
    const member = this.Member();
    if (!('parameters' in member)) return [];
    return [member, ...member.overloads ?? []].map(signature => ({
      parts: FormatSignature(signature),
      signature,
    }));
  });

  protected readonly Value = computed(() => {
    const member = this.Member();
    return 'type' in member ? FormatType(member.type) : [];
  });
}
